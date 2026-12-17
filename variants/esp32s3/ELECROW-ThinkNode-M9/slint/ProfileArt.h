#pragma once
#include "../FlipCtlIcons.h"
#include "Raster.h"

namespace flipctl::profile_art
{
// Shared 14px icons keep the same baselines as the FlipCTL menu assets.
inline constexpr icons::LocalMask upBits({0x0180, 0x03c0, 0x07e0, 0x0db0, 0x1998, 0x0180, 0x0180, 0x0180, 0x0180, 0, 0x1008,
                                          0x1ff8, 0, 0});
inline constexpr icons::LocalMask downBits({0x0180, 0x0180, 0x0180, 0x0180, 0x1998, 0x0db0, 0x07e0, 0x03c0, 0x0180, 0, 0x1008,
                                            0x1ff8, 0, 0});
inline constexpr icons::LocalMask clockBits({0x03c0, 0x0c30, 0x1008, 0x2184, 0x2184, 0x2184, 0x2184, 0x20c4, 0x2064, 0x2004,
                                             0x1008, 0x0c30, 0x03c0, 0});
inline constexpr icons::LocalMask pinBits({0x03c0, 0x07e0, 0x0c30, 0x1818, 0x1998, 0x1998, 0x1818, 0x0c30, 0x0660, 0x03c0, 0x0180,
                                           0x0180, 0, 0x0ff0});
inline constexpr icons::LocalMask cloudBits({0, 0, 0x03c0, 0x0660, 0x0c30, 0x1c38, 0x300c, 0x2004, 0x2004, 0x300c, 0x1ff8, 0, 0,
                                             0});
inline constexpr icons::LocalMask hopsBits({0, 0x03c0, 0x0240, 0x0240, 0x03c0, 0x0180, 0x0ff0, 0x0810, 0x0810, 0x1e78, 0x1248,
                                            0x1248, 0x1e78, 0});
inline constexpr icons::LocalMask rulerBits({0, 0, 0, 0x3ffc, 0x2aa4, 0x2aa4, 0x2224, 0x2004, 0x3ffc, 0, 0, 0, 0, 0});
inline constexpr auto Upload = icons::frames<14, 14, 16>(upBits.pixels);
inline constexpr auto Download = icons::frames<14, 14, 16>(downBits.pixels);
inline constexpr auto Clock = icons::frames<14, 14, 16>(clockBits.pixels);
inline constexpr auto Pin = icons::frames<14, 14, 16>(pinBits.pixels);
inline constexpr auto Cloud = icons::frames<14, 14, 16>(cloudBits.pixels);
inline constexpr auto Hops = icons::frames<14, 14, 16>(hopsBits.pixels);
inline constexpr auto Ruler = icons::frames<14, 14, 16>(rulerBits.pixels);

enum class Scene { Broker, Route, Radio, Position, Invite, Journal, Power, Request };

class Picture
{
    uint8_t bits[44][12]{};
    void dot(int x, int y, bool lit = true)
    {
        if (unsigned(x) >= 96 || unsigned(y) >= 44)
            return;
        auto &b = bits[y][x / 8];
        if (lit)
            b |= 1u << (x & 7);
        else
            b &= ~(1u << (x & 7));
    }
    void line(int x, int y, int u, int v)
    {
        int dx = std::abs(u - x), sx = x < u ? 1 : -1, dy = -std::abs(v - y), sy = y < v ? 1 : -1, err = dx + dy;
        for (;;) {
            dot(x, y);
            if (x == u && y == v)
                break;
            int twice = err * 2;
            if (twice >= dy) {
                err += dy;
                x += sx;
            }
            if (twice <= dx) {
                err += dx;
                y += sy;
            }
        }
    }
    void box(int x, int y, int w, int h, bool lit = true)
    {
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i)
                dot(x + i, y + j, lit);
    }
    void disk(int x, int y, int r, bool lit)
    {
        for (int j = -r; j <= r; ++j)
            for (int i = -r; i <= r; ++i)
                if (i * i + j * j <= r * r)
                    dot(x + i, y + j, lit);
    }
    void handheld(int offset = 0)
    {
        box(offset + 7, 4, 3, 7);
        box(offset + 4, 10, 19, 27);
        box(offset + 5, 11, 17, 25, false);
        box(offset + 7, 13, 13, 11);
        box(offset + 8, 14, 11, 9, false);
        for (int i = 0; i < 3; i++)
            box(offset + 10 + i * 3, 20 - i * 2, 2, 2 + i * 2);
        for (int y = 27; y < 35; y += 3)
            for (int x = 7; x < 20; x += 4)
                box(offset + x, y, 2, 2);
    }
    void cloud()
    {
        for (int inset = 0; inset <= 2; inset += 2) {
            disk(71, 24, 8 - inset, !inset);
            disk(79, 18, 10 - inset, !inset);
            disk(87, 25, 7 - inset, !inset);
            box(70, 21 + inset, 18, 12 - 2 * inset, !inset);
        }
        for (int i = 0; i < 3; ++i)
            box(73 + 5 * i, 24, 3, 3);
    }
    void wire(int y, bool reverse, bool active, unsigned phase)
    {
        if (!active) {
            for (int i = 28; i < 61; i += 4)
                dot(i, y);
            return;
        }
        int end = reverse ? 27 : 59;
        line(27, y, 59, y);
        for (int i = 1; i <= 4; ++i)
            line(end + (reverse ? i : -i), y - i, end + (reverse ? i : -i), y + i);
        const int x = reverse ? 55 - 2 * int(phase) : 30 + 2 * int(phase);
        box(x - 1, y - 3, 6, 7, false);
        box(x, y - 2, 4, 5);
    }
    void landscape(unsigned phase, bool moving)
    {
        for (int x = 0; x < 96; ++x) {
            int y = std::min({11 + std::abs(19 - x), 18 + std::abs(37 - x), 8 + std::abs(70 - x), 17 + std::abs(85 - x)});
            dot(x, y);
            if (y < 18)
                dot(x, y + 3);
            if (x % 4 == 0)
                dot(x, 40);
        }
        disk(45, 8, 5, true);
        disk(45, 8, 3, false);
        for (int i = 0; i < 3; ++i)
            line(1, 34 + i * 2, 20 - i * 4, 34 + i * 2);
        const int x = moving ? 25 + int(phase) * 3 : 44, y = 32 - (x - 25) / 6;
        for (int i = 21; i < x - 4; i += 5)
            box(i, 33 - (i - 21) / 6, 2, 2);
        disk(x, y - 6, 6, true);
        disk(x, y - 6, 3, false);
        for (int i = 0; i < 5; ++i)
            box(x - i, y + 3 - i, i * 2 + 1, 1);
        line(x - 4, y + 5, x + 4, y + 5);
    }
    void antenna(unsigned phase, bool active)
    {
        disk(47, 12, 3, true);
        line(47, 15, 37, 39);
        line(47, 15, 57, 39);
        line(33, 39, 61, 39);
        line(44, 23, 53, 30);
        line(50, 23, 41, 30);
        line(41, 30, 56, 38);
        line(53, 30, 38, 38);
        for (int side : {-1, 1}) {
            for (int ring = 0; ring < 3; ++ring) {
                int r = 7 + ring * 6;
                for (int y = -9; y <= 9; ++y) {
                    const int x = r - (y * y) / (2 * r);
                    if (std::abs(y) > r * 2 / 3)
                        continue;
                    dot(47 + side * x, 12 + y);
                    if (active && phase / 4 == unsigned(ring))
                        dot(47 + side * (x + 1), 12 + y);
                }
            }
            for (int i = 0; i < 6; ++i) {
                int height = 3 + i * 2;
                box(46 + side * (40 - 4 * i), 39 - height, 3, height);
            }
        }
    }

  public:
    void paint(Raster &out, Scene scene, unsigned phase, bool send, bool receive)
    {
        if (scene == Scene::Request) {
            handheld();
            line(78, 11, 67, 37);
            line(78, 11, 89, 37);
            line(67, 37, 89, 37);
            line(73, 24, 84, 31);
            line(83, 24, 72, 31);
            disk(78, 11, 3, true);
            if (receive)
                wire(22, true, true, phase);
            else if (send) {
                line(39, 23, 45, 29);
                line(45, 29, 55, 15);
            } else {
                line(40, 15, 54, 29);
                line(40, 29, 54, 15);
            }
        } else if (scene == Scene::Invite) {
            handheld();
            handheld(68);
            if (send || receive)
                wire(22, receive, true, phase);
            else {
                disk(47, 17, 7, true);
                disk(47, 17, 5, false);
                box(37, 17, 21, 15);
                disk(47, 23, 2, false);
                box(46, 24, 3, 5, false);
            }
        } else if (scene == Scene::Journal) {
            for (int y = 10; y <= 30; y += 10) {
                box(3, y, 19, 6);
                box(6, y + 2, 9, 2, false);
            }
            wire(22, false, send, phase);
            box(69, 6, 23, 31);
            box(71, 16, 19, 19, false);
            for (int x = 72; x < 90; x += 4)
                box(x, 8, 2, 6, false);
            if (!send && receive) {
                line(75, 25, 79, 29);
                line(79, 29, 86, 21);
            } else if (!send) {
                line(76, 21, 84, 29);
                line(84, 21, 76, 29);
            }
        } else if (scene == Scene::Power) {
            box(11, 10, 63, 26);
            box(74, 17, 5, 12);
            box(13, 12, 59, 22, false);
            for (unsigned k = 0; k < phase && k < 10; ++k)
                box(15 + int(k) * 5, 14, 4, 18);
        } else if (scene == Scene::Position)
            landscape(phase, send);
        else if (scene == Scene::Radio)
            antenna(phase, send);
        else {
            handheld();
            cloud();
            wire(17, false, send, phase);
            wire(28, true, receive, phase);
        }
        // 96x44, byte aligned. Only rows with changed bits reach the SPI driver.
        for (unsigned y = 0; y < 44; ++y)
            for (unsigned x = 0; x < 12; ++x)
                out.store(2 + x, 43 + y, bits[y][x]);
    }
};
} // namespace flipctl::profile_art
