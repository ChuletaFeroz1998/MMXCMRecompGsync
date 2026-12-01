#include "memcard.h"
#include "gcclock.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <random>
#include <stdexcept>
#include <system_error>
#ifdef _WIN32
#include <io.h>
#include <share.h>
#else
#include <sys/file.h>
#include <unistd.h>
#endif

namespace {
namespace fs = std::filesystem;
constexpr size_t sector_size = 8192, mbit = 128 * 1024;
enum : uint8_t {
    size_id = 0x00, read_array = 0x52, set_irq = 0x81, read_status = 0x83,
    vendor_id = 0x85, clear_status = 0x89, sector_erase = 0xf1, page_program = 0xf2,
};

void put16(uint8_t* p, uint16_t value) {
    p[0] = static_cast<uint8_t>(value >> 8);
    p[1] = static_cast<uint8_t>(value);
}

void checksum(const uint8_t* start, size_t count, uint8_t* dest) {
    uint16_t sum = 0, inverse = 0;
    for (size_t i = 0; i < count; i += 2) {
        uint16_t word = static_cast<uint16_t>((start[i] << 8) | start[i + 1]);
        sum += word;
        inverse += static_cast<uint16_t>(~word);
    }
    put16(dest, sum == 0xffff ? 0 : sum);
    put16(dest + 2, inverse == 0xffff ? 0 : inverse);
}

std::vector<uint8_t> formatted_card(bool japanese) {
    constexpr unsigned capacity = 16;  // 251 usable blocks
    std::vector<uint8_t> image(capacity * mbit, 0xff);
    auto* header = image.data();
    std::random_device random;
    for (int i = 0; i < 12; ++i) header[i] = static_cast<uint8_t>(random());
    uint64_t ticks = uint64_t(gc_clock_seconds()) * 40500000;
    for (int i = 19; i >= 12; --i, ticks >>= 8) header[i] = static_cast<uint8_t>(ticks);
    std::fill(header + 0x14, header + 0x26, 0);
    put16(header + 0x22, capacity);
    put16(header + 0x24, japanese ? 1 : 0);
    checksum(header, 0x1fc, header + 0x1fc);

    for (int i : {1, 2}) {
        auto* directory = header + i * sector_size;
        put16(directory + 0x1ffa, 0);
        checksum(directory, 0x1ffc, directory + 0x1ffc);
    }
    for (int i : {3, 4}) {
        auto* allocation = header + i * sector_size;
        std::fill_n(allocation, sector_size, 0);
        put16(allocation + 6, image.size() / sector_size - 5);
        put16(allocation + 8, 4);
        checksum(allocation + 4, sector_size - 4, allocation);
    }
    return image;
}

std::runtime_error file_error(const fs::path& path) {
    return std::runtime_error(path.string() + ": " + std::strerror(errno));
}

std::FILE* open_file(const fs::path& path, const char* mode) {
#ifdef _WIN32
    std::wstring wide_mode(mode, mode + std::strlen(mode));
    return _wfopen(path.c_str(), wide_mode.c_str());
#else
    return std::fopen(path.c_str(), mode);
#endif
}

bool sync_file(std::FILE* f) {
    if (std::fflush(f) != 0) return false;
#ifdef _WIN32
    return _commit(_fileno(f)) == 0;
#else
    return fsync(fileno(f)) == 0;
#endif
}
}

GameCubeCard::GameCubeCard(const fs::path& path, bool japanese) {
    if (path.has_parent_path()) fs::create_directories(path.parent_path());
    auto lock_path = path;
    lock_path += ".lock";
#ifdef _WIN32
    lock.reset(_wfsopen(lock_path.c_str(), L"a+b", _SH_DENYRW));
    if (!lock) throw file_error(lock_path);
#else
    lock.reset(open_file(lock_path, "a+b"));
    if (!lock || flock(fileno(lock.get()), LOCK_EX | LOCK_NB) != 0) throw file_error(lock_path);
#endif
    if (!fs::exists(path)) {
        // Publish only the finished card. A crash while formatting cannot
        // leave a half-written image at the player's chosen path.
        auto fresh = formatted_card(japanese);
        auto temp = path;
        temp += ".new-" + std::to_string(std::random_device{}());
        File staging(open_file(temp, "wbx"), std::fclose);
        if (!staging) throw file_error(temp);
        try {
            if (std::fwrite(fresh.data(), 1, fresh.size(), staging.get()) != fresh.size() || !sync_file(staging.get()))
                throw file_error(temp);
            staging.reset();
            fs::rename(temp, path);
        } catch (...) {
            staging.reset();
            std::error_code ignored;
            fs::remove(temp, ignored);
            throw;
        }
    }
    auto size = fs::file_size(path);
    if (size < 4 * mbit || size > 128 * mbit || (size & (size - 1)))
        throw std::runtime_error(path.string() + ": unsupported raw GameCube card size (" + std::to_string(size) + " bytes)");
    file.reset(open_file(path, "r+b"));
    if (!file) throw file_error(path);
    bytes.resize(size);
    if (std::fread(bytes.data(), 1, bytes.size(), file.get()) != bytes.size()) throw file_error(path);
}

std::array<uint8_t, 12> GameCubeCard::flash_id() const {
    // The IPL remembers the card's factory ID in SRAM. The header stores
    // it mixed with the format tick using the SDK's 32-bit LCG constants.
    uint64_t seed = 0;
    for (int i = 12; i < 20; ++i) seed = (seed << 8) | bytes[i];
    auto next = [](uint64_t n) { return (n * 1103515245 + 12345) >> 16; };
    std::array<uint8_t, 12> result;
    for (size_t i = 0; i < result.size(); ++i) {
        seed = next(seed);
        result[i] = static_cast<uint8_t>(bytes[i] - seed);
        seed = next(seed) & 0x7fff;
    }
    return result;
}

void GameCubeCard::flush_range(size_t start, std::span<const uint8_t> data, uint8_t error_bit) {
    // Write only the flash bytes the guest programmed. The SDK maintains
    // its redundant directory and allocation blocks in their original order.
    size_t count = data.size();
    bool ok = std::fseek(file.get(), static_cast<long>(start), SEEK_SET) == 0 &&
              std::fwrite(data.data(), 1, count, file.get()) == count &&
              std::fflush(file.get()) == 0;
    if (ok && (start + count) % sector_size == 0) ok = sync_file(file.get());
    if (ok) {
        std::memcpy(bytes.data() + start, data.data(), count);
    } else {
        std::fprintf(stderr, "card: write at 0x%zx failed: %s\n", start, std::strerror(errno));
        std::clearerr(file.get());
        if (std::fseek(file.get(), static_cast<long>(start), SEEK_SET) == 0)
            std::fread(bytes.data() + start, 1, count, file.get());
        status |= error_bit;
    }
    status = (status & ~1u) | 0x80;
    complete_at = Clock::now() + std::chrono::microseconds(100);
}

void GameCubeCard::finish_program() {
    uint32_t block = address & ~511u;
    size_t count = cursor - 5;
    if (count <= page.size() && count <= 512 - (address & 511)) {
        flush_range(address, std::span(page).first(count), 0x08);
        return;
    }
    std::array<uint8_t, 512> segment;
    std::copy_n(bytes.data() + block, segment.size(), segment.begin());
    for (size_t i = 0; i < count; ++i)
        segment[(address + i) & 511] = page[i % page.size()];
    flush_range(block, segment, 0x08);
}

void GameCubeCard::select(bool selected) {
    if (selected) {
        cursor = 0;
    } else if (command == sector_erase && cursor >= 3) {
        size_t start = address & ~(sector_size - 1);
        std::array<uint8_t, sector_size> erased;
        erased.fill(0xff);
        flush_range(start, erased, 0x10);
    } else if (command == page_program && cursor > 5) {
        finish_program();
    }
}

void GameCubeCard::update() {
    if ((status & 0x80) && Clock::now() >= complete_at) {
        status = (status & ~0x80u) | 1;
        irq_pending = true;
    }
}

bool GameCubeCard::interrupt() {
    update();
    return irq_enabled && irq_pending;
}

uint8_t GameCubeCard::transfer(uint8_t byte) {
    auto index = cursor++;
    if (!index) {
        command = byte;
        address = 0;
        if (command == clear_status) {
            update();
            status &= ~0x18u;
            irq_pending = false;
        }
        return 0xff;
    }
    switch (command) {
    case size_id:
        if (index == 1) return 0x80;
        return ((index - 2) % 4 == 3) ? static_cast<uint8_t>(bytes.size() / mbit) : 0;
    case vendor_id: return (index > 1 && (index & 1)) ? 0x21 : 0xc2;
    case read_status: update(); return status;
    case set_irq: if (index == 1) irq_enabled = byte != 0; break;
    case read_array:
    case sector_erase:
    case page_program:
        switch (index) {
        case 1: address = static_cast<uint32_t>(byte) << 17; break;
        case 2: address |= static_cast<uint32_t>(byte) << 9; break;
        case 3: address |= (byte & 3) << 7; break;
        case 4: address |= byte & 127; break;
        default:
            if (command == page_program) page[(index - 5) % page.size()] = byte;
            if (command == read_array && index >= 9) {
                uint8_t result = bytes[address];
                address = (address & ~511u) | ((address + 1) & 511);
                return result;
            }
        }
        address &= static_cast<uint32_t>(bytes.size() - 1);
        break;
    }
    return 0xff;
}
