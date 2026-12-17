    struct HistoryJob {
        struct Source {
            uint32_t number;
            std::string path;
            size_t size;
            uint64_t hash = 0;
        };
        std::vector<Source> sources;
        File directory, file;
        size_t total = 0, index = 0;
        uint32_t sequence = 0, owner;
        bool deletions = true;
        legacy::Collector collector;
        legacy::Stream reader;

        explicit HistoryJob(uint32_t id) : owner(id), collector(id) {}
        ~HistoryJob()
        {
            concurrency::LockGuard guard(spiLock);
            directory.close();
            file.close();
        }

        bool inventory()
        {
            concurrency::LockGuard guard(spiLock);
            auto entry = directory.openNextFile();
            if (!entry) {
                directory.close();
                std::sort(sources.begin(), sources.end(), [](const auto &a, const auto &b) { return a.number < b.number; });
                for (size_t i = 1; i < sources.size(); ++i)
                    if (sources[i - 1].number == sources[i].number)
                        return false;
                return !sources.empty();
            }
            uint32_t number = 0;
            const std::string name = entry.name();
            if (entry.isDirectory() || !legacy::logNumber(name, number))
                return true;
            const size_t size = entry.size();
            if (sources.size() == 64 || size > 128 * 1024 - total)
                return false;
            total += size;
            sources.push_back({number, "/messages/" + name.substr(name.find_last_of('/') + 1), size});
            return true;
        }

        bool advance()
        {
            if (directory)
                return inventory();
            auto &source = sources[index];
            if (!file) {
                concurrency::LockGuard guard(spiLock);
                file = FSCom.open(source.path.c_str(), FILE_O_READ);
                if (!file || file.size() != source.size)
                    return false;
            }
            const auto result = reader.step(source.size, [&](uint8_t *dst, size_t n) {
                concurrency::LockGuard guard(spiLock);
                return file.read(dst, n);
            }, [&](const legacy::Record &record) {
                ++sequence;
                if (deletions)
                    return collector.recordDeletion(record, sequence);
                collector.recordMessage(record, sequence, [&](const legacy::Record &item) {
                    return messageStore.containsM9Message({item.timestamp, item.from, item.to, item.channel, item.status, item.text});
                });
                return true;
            });
            if (result != legacy::Stream::State::Complete)
                return result == legacy::Stream::State::Pending;
            {
                concurrency::LockGuard guard(spiLock);
                file.close();
            }
            if (deletions)
                source.hash = reader.hash;
            else if (reader.hash != source.hash)
                return false;
            reader.pos = reader.end = reader.loaded = 0;
            reader.hash = legacy::Stream::initialHash;
            if (++index == sources.size() && deletions) {
                deletions = false;
                index = sequence = 0;
            }
            return true;
        }
    };
    std::unique_ptr<HistoryJob> historyJob;
    ImportState historyState = ImportState::Idle;
    ImportState importState() const override { return historyState; }
    void cancelImport() override
    {
        historyJob.reset();
        historyState = ImportState::Idle;
    }
    bool importHistory()
    {
        auto job = std::unique_ptr<HistoryJob>(new (std::nothrow) HistoryJob(nodeDB->getNodeNum()));
        if (!job)
            return false;
        {
            concurrency::LockGuard guard(spiLock);
            job->directory = FSCom.open("/messages", FILE_O_READ);
            if (!job->directory || !job->directory.isDirectory())
                return false;
        }
        historyJob = std::move(job);
        historyState = ImportState::Reading;
        return true;
    }
    void pollHistory()
    {
        auto &job = *historyJob;
        bool ok = nodeDB->getNodeNum() == job.owner && job.advance();
        if (ok && (job.directory || job.index < job.sources.size()))
            return;
        if (ok) {
            std::vector<M9ImportedMessage> messages;
            messages.reserve(job.collector.messages().size());
            for (const auto &r : job.collector.messages())
                messages.push_back({r.timestamp, r.from, r.to, r.channel, r.status, r.text});
            ok = messageStore.importM9Messages(messages);
            if (ok)
                syncChats(true);
        }
        historyJob.reset();
        historyState = ok ? ImportState::Done : ImportState::Failed;
        dirty = true;
    }
