#pragma once
#include "MapTransfer.h"
#ifndef M9_MAP_TRANSFER_TEST
#include "SPILock.h"
#include "concurrency/LockGuard.h"
#include <SD.h>
#include <WiFi.h>
#include <esp_random.h>
#include <lwip/sockets.h>
#endif
#include <algorithm>
#include <cerrno>
#include <memory>
#include <new>

namespace flipctl
{
class MapTransferNative
{
    struct Store {
        bool exists(const char *path) { return SD.exists(path); }
        bool rename(const char *from, const char *to) { return SD.rename(from, to); }
        bool remove(const char *path) { return SD.remove(path); }
    };
    struct StageSource {
        File &file;
        uint32_t length;
        uint32_t size() const { return length; }
        bool read(uint32_t offset, uint8_t *bytes, size_t count)
        {
            if (!spiLock) return false;
            concurrency::LockGuard guard(spiLock);
            return file.seek(offset) && file.read(bytes, count) == count;
        }
    };

    MapTransfer service;
    MapImageCheck image;
    std::unique_ptr<WiFiServer> listener, dataListener;
    WiFiClient control, data;
    IPAddress address;
    File stage, checking;
    uint32_t checkedLength = 0;
    char line[192]{}, reply[192]{};
    size_t lineLength = 0, replyLength = 0, replySent = 0;
    std::array<uint8_t, 128> input{};
    size_t inputPosition = 0, inputLength = 0;
    std::array<uint8_t, 4096> chunk{};
    bool hasControl = false, hasData = false, staged = false, receiving = false, validating = false, closing = false, stopAfterReply = false;
    MapTransferError completionError = MapTransferError::None;

    static void wipe(char *p, size_t length)
    {
        volatile char *bytes = p;
        while (length--) *bytes++ = 0;
    }
    void queue(unsigned code, const char *message)
    {
        const int length = std::snprintf(reply, sizeof(reply), "%u %s\r\n", code, message);
        replyLength = length > 0 ? std::min<size_t>(length, sizeof(reply) - 1) : 0;
        replySent = 0;
    }
    bool flushReply()
    {
        if (replySent == replyLength) return true;
        const int fd = control.fd();
        if (fd < 0) return false;
        const int sent = ::send(fd, reply + replySent, replyLength - replySent, MSG_DONTWAIT);
        if (sent > 0) replySent += size_t(sent);
        else if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) return false;
        return true;
    }
    bool recover()
    {
        if (!spiLock) return false;
        concurrency::LockGuard guard(spiLock);
        if (SD.cardType() == CARD_NONE || (!SD.exists(MapFiles::directory) && !SD.mkdir(MapFiles::directory)))
            return false;
        Store store;
        return MapFiles::recover(store);
    }
    void closeDataSocket()
    {
        data.stop();
        hasData = false;
        if (dataListener) dataListener->stop();
    }
    void closeData()
    {
        closeDataSocket();
        service.passiveClosed();
    }
    void discardStage()
    {
        closeData();
        if (spiLock) {
            concurrency::LockGuard guard(spiLock);
            if (stage) stage.close();
            if (checking) checking.close();
            if (staged && SD.exists(MapFiles::staging)) SD.remove(MapFiles::staging);
        }
        staged = receiving = validating = false;
    }
    void closeClient()
    {
        discardStage();
        control.stop();
        service.disconnect();
        hasControl = closing = stopAfterReply = false;
        replyLength = replySent = lineLength = inputPosition = inputLength = 0;
        wipe(line, sizeof(line));
        wipe(reinterpret_cast<char *>(input.data()), input.size());
    }
    void shutdown(MapTransferError error, bool complete = false)
    {
        closeClient();
        if (listener) listener->stop();
        listener.reset();
        dataListener.reset();
        if (complete) service.completeAndStop(error);
        else service.stop(error);
    }
    bool openStage(uint32_t now)
    {
        if (!spiLock) return false;
        concurrency::LockGuard guard(spiLock);
        if (SD.cardType() == CARD_NONE || SD.exists(MapFiles::staging) || SD.exists(MapFiles::previous))
            return false;
        stage = SD.open(MapFiles::staging, FILE_WRITE);
        if (!stage) return false;
        staged = receiving = true;
        service.beginData(now);
        return true;
    }
    bool beginValidation()
    {
        if (!spiLock) return false;
        concurrency::LockGuard guard(spiLock);
        if (!stage) return false;
        stage.flush();
        const bool ok = !stage.getWriteError();
        stage.close();
        checking = SD.open(MapFiles::staging, FILE_READ);
        if (!ok || !checking || checking.size() != service.status().bytes) {
            if (checking) checking.close();
            return false;
        }
        checkedLength = checking.size();
        image = {};
        receiving = false;
        validating = true;
        return true;
    }
    void transferError(unsigned code, const char *message, MapTransferError error)
    {
        discardStage();
        service.finished(false, error);
        queue(code, message);
    }
    void validateStep()
    {
        StageSource source{checking, checkedLength};
        const auto result = image.advance(source);
        if (result == MapImageCheck::State::Pending) return;
        {
            concurrency::LockGuard guard(spiLock);
            checking.close();
        }
        validating = false;
        if (result != MapImageCheck::State::Valid) {
            transferError(550, "Invalid or unsupported IMG", MapTransferError::InvalidMap);
            return;
        }
        MapFiles::Commit resultCommit;
        {
            concurrency::LockGuard guard(spiLock);
            Store store;
            resultCommit = MapFiles::commit(store);
        }
        if (resultCommit == MapFiles::Commit::Complete || resultCommit == MapFiles::Commit::PreviousRetained) {
            staged = false;
            service.finished(true);
            queue(226, resultCommit == MapFiles::Commit::Complete ? "Map stored" : "Map stored; cleanup required");
            completionError = resultCommit == MapFiles::Commit::Complete ? MapTransferError::None : MapTransferError::Storage;
            closing = stopAfterReply = true;
            return;
        }
        transferError(451, "Map not installed", MapTransferError::Storage);
    }
    void receiveData(uint32_t now)
    {
        if (!hasData && dataListener) {
            auto candidate = dataListener->accept();
            if (candidate) {
                if (candidate.remoteIP() != control.remoteIP()) candidate.stop();
                else { data = candidate; hasData = true; }
            }
        }
        if (!hasData) {
            if (service.dataExpired(now)) transferError(425, "Data timeout", MapTransferError::Timeout);
            return;
        }
        for (unsigned i = 0; i < 4; ++i) {
            const int count = ::recv(data.fd(), chunk.data(), chunk.size(), MSG_DONTWAIT);
            if (!count) {
                closeData();
                if (!beginValidation()) transferError(451, "Write failed", MapTransferError::Storage);
                return;
            }
            if (count < 0) {
                if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
                    transferError(426, "Data connection failed", MapTransferError::Network);
                break;
            }
            if (!service.dataBytes(unsigned(count), now)) {
                transferError(552, "Map too large", MapTransferError::Storage);
                return;
            }
            size_t written;
            {
                concurrency::LockGuard guard(spiLock);
                written = stage.write(chunk.data(), count);
            }
            if (written != size_t(count)) {
                transferError(451, "Write failed", MapTransferError::Storage);
                return;
            }
        }
        if (service.dataExpired(now)) {
            transferError(426, "Data timeout", MapTransferError::Timeout);
        }
    }
    void passive(MapTransfer::Action action)
    {
        closeDataSocket();
        dataListener->begin();
        if (!*dataListener) {
            service.passiveClosed();
            queue(425, "Passive listener unavailable");
            return;
        }
        if (action == MapTransfer::Action::ExtendedPassive) {
            queue(229, "Entering Extended Passive Mode (|||2122|)");
        } else {
            char message[96];
            std::snprintf(message, sizeof(message), "Entering Passive Mode (%u,%u,%u,%u,%u,%u)",
                          unsigned(address[0]), unsigned(address[1]), unsigned(address[2]), unsigned(address[3]),
                          unsigned(MapTransfer::passivePort >> 8), unsigned(MapTransfer::passivePort & 255));
            queue(227, message);
        }
    }
    void processLine(uint32_t now)
    {
        line[lineLength] = 0;
        const auto result = service.command(line, now);
        wipe(line, sizeof(line));
        lineLength = 0;
        if (result.action == MapTransfer::Action::Stop) {
            shutdown(MapTransferError::Authentication);
        } else if (result.action == MapTransfer::Action::Passive || result.action == MapTransfer::Action::ExtendedPassive) {
            passive(result.action);
        } else if (result.action == MapTransfer::Action::Store) {
            if (openStage(now)) queue(150, "Opening data");
            else { closeData(); queue(550, "Map storage unavailable"); }
        } else {
            if (!service.passiveReady()) closeData();
            if (result.action == MapTransfer::Action::Quit) { discardStage(); closing = true; }
            queue(result.code, result.message);
        }
    }

  public:
    MapTransferStatus status() const { return service.status(); }
    bool start(uint32_t now)
    {
        if (service.active()) return false;
        if (WiFi.status() != WL_CONNECTED) { service.stop(MapTransferError::Network); return false; }
        address = WiFi.localIP();
        if (address == IPAddress(0, 0, 0, 0)) { service.stop(MapTransferError::Network); return false; }
        if (!recover()) { service.stop(MapTransferError::Storage); return false; }
        listener.reset(new (std::nothrow) WiFiServer(address, MapTransfer::controlPort, 1));
        dataListener.reset(new (std::nothrow) WiFiServer(address, MapTransfer::passivePort, 1));
        if (!listener || !dataListener) { shutdown(MapTransferError::Network); return false; }
        listener->begin();
        if (!*listener) { shutdown(MapTransferError::Network); return false; }
        char host[16];
        std::snprintf(host, sizeof(host), "%u.%u.%u.%u", unsigned(address[0]), unsigned(address[1]),
                      unsigned(address[2]), unsigned(address[3]));
        const uint32_t pin = 10000000u + esp_random() % 90000000u;
        if (!service.start(now, pin, host)) { shutdown(MapTransferError::Network); return false; }
        return true;
    }
    void stop() { shutdown(MapTransferError::None); }
    void poll(uint32_t now)
    {
        if (!service.active()) return;
        if (WiFi.status() != WL_CONNECTED || WiFi.localIP() != address) { shutdown(MapTransferError::Network); return; }
        if (service.serviceExpired(now)) { shutdown(MapTransferError::Timeout); return; }
        if (hasControl && (receiving || validating)) {
            uint8_t byte;
            const int peeked = ::recv(control.fd(), &byte, 1, MSG_DONTWAIT | MSG_PEEK);
            if (!peeked || (peeked < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
                closeClient();
            }
        }
        if (!hasControl) {
            auto candidate = listener->accept();
            if (!candidate) return;
            control = candidate;
            hasControl = true;
            service.connect(now);
            queue(220, "Map upload ready");
        }
        if (!flushReply()) { if (stopAfterReply) shutdown(completionError, true); else closeClient(); return; }
        if (replySent != replyLength) return;
        if (closing) { if (stopAfterReply) shutdown(completionError, true); else closeClient(); return; }
        if (validating) { validateStep(); return; }
        if (receiving) { receiveData(now); return; }
        if (service.controlExpired(now)) { closeClient(); return; }
        if (inputPosition == inputLength) {
            const int count = ::recv(control.fd(), input.data(), input.size(), MSG_DONTWAIT);
            if (!count) { closeClient(); return; }
            if (count < 0) {
                if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) closeClient();
                return;
            }
            inputPosition = 0;
            inputLength = size_t(count);
        }
        while (inputPosition < inputLength) {
            const int c = input[inputPosition];
            input[inputPosition++] = 0;
            if (c == '\r') continue;
            if (c == '\n') { processLine(now); return; }
            if (c < 32 || c > 126 || lineLength + 1 >= sizeof(line)) { closeClient(); return; }
            line[lineLength++] = char(c);
        }
    }
};
} // namespace flipctl
