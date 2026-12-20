#include "CalcStorage.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "pal/fs.hpp"

namespace {

namespace pfs = flint::pal::fs;

constexpr char MAGIC[] = "#Calc1 ";
constexpr size_t GENERATION_OFFSET = sizeof(MAGIC) - 1;
constexpr size_t CHECKSUM_OFFSET = GENERATION_OFFSET + 9;
constexpr size_t HEADER_SIZE = CHECKSUM_OFFSET + 9;

enum class SlotState { Missing, Invalid, IoError, Legacy, Candidate, Complete };

struct Slot {
    SlotState state;
    uint32_t generation = 0;
    uint32_t hash = 0;
    uint32_t expected = 0;
    bool matches = false;
    pfs::File file{};

    bool close() {
        if (!file.handle) return true;
        const pfs::Status res = pfs::close(file);
        return res == pfs::Status::Ok;
    }
};

// Same reflected CRC-32 as #Calc1. The table is evaluated at build time
// in VROM, not charged to the task stack, heap or static writable RAM.
struct CrcBytes {
    uint32_t lut[256]{};
    constexpr CrcBytes() {
        for (uint32_t i=0; i<256; ++i) {
            uint32_t v=i;
            for (int k=0; k<8; ++k) v=(v>>1) ^ ((v&1) ? 0xedb88320U : 0);
            lut[i]=v;
        }
    }
    inline __attribute__((always_inline)) uint32_t step(uint32_t h, char c) const {
        return (h>>8) ^ lut[(h ^ static_cast<unsigned char>(c)) & 255U];
    }
};

uint32_t checksum(uint32_t hash, const char *data, size_t size) {
    static constexpr CrcBytes bytes{};
    while (size >= 4) {
        hash = bytes.step(hash, data[0]);
        hash = bytes.step(hash, data[1]);
        hash = bytes.step(hash, data[2]);
        hash = bytes.step(hash, data[3]);
        data += 4;
        size -= 4;
    }
    while (size--) hash = bytes.step(hash, *data++);
    return hash;
}

bool readHex(const char *text, uint32_t &value) {
    value = 0;
    for (int i = 0; i < 8; ++i) {
        unsigned digit = static_cast<unsigned>(text[i] - '0');
        if (digit > 9) {
            digit = static_cast<unsigned>(text[i] - 'a') + 10U;
            if (text[i] < 'a' || digit > 15) return false;
        }
        value = (value << 4) | digit;
    }
    return true;
}

void writeHex(char *text, uint32_t value) {
    for (int i = 7; i >= 0; --i) {
        text[i] = "0123456789abcdef"[value & 15U];
        value >>= 4;
    }
}

bool readAll(pfs::File &file, char *data, uint32_t size) {
    uint32_t read = 0;
    return pfs::read(file, data, size, &read) == pfs::Status::Ok && read == size;
}

bool writeAll(pfs::File &file, const char *data, uint32_t size) {
    uint32_t written = 0;
    return pfs::write(file, data, size, &written) == pfs::Status::Ok && written == size;
}

Slot readHeader(pfs::File &file, size_t max_payload, bool allow_legacy) {
    const uint32_t size = pfs::size(file);
    if (size >= HEADER_SIZE && size - HEADER_SIZE > max_payload) return {SlotState::Invalid};

    char header[HEADER_SIZE];
    const uint32_t header_read = size < HEADER_SIZE ? size : HEADER_SIZE;
    if (header_read > 0 && !readAll(file, header, header_read)) return {SlotState::IoError};

    const size_t prefix_size = header_read < GENERATION_OFFSET ? header_read : GENERATION_OFFSET;
    if (prefix_size == 0 || memcmp(header, MAGIC, prefix_size) != 0) {
        return {allow_legacy && size <= max_payload ? SlotState::Legacy : SlotState::Invalid};
    }
    uint32_t generation, expected;
    if (header_read != HEADER_SIZE || header[CHECKSUM_OFFSET - 1] != ' ' ||
        header[HEADER_SIZE - 1] != '\n' ||
        !readHex(header + GENERATION_OFFSET, generation) ||
        !readHex(header + CHECKSUM_OFFSET, expected)) {
        return {SlotState::Invalid};
    }

    return {SlotState::Candidate, generation, checksum(UINT32_MAX, header, CHECKSUM_OFFSET), expected};
}

Slot inspect(const char *path, size_t max_payload, bool allow_legacy) {
    pfs::File file{};
    const pfs::Status res = pfs::open(file, path, pfs::OpenMode::Read);
    if (res == pfs::Status::NoFile) return {SlotState::Missing};
    if (res != pfs::Status::Ok) return {SlotState::IoError};
    Slot slot = readHeader(file, max_payload, allow_legacy);
    slot.file = file;
    return slot;
}

bool allocatePayload(char **data, size_t n) {
    free(*data);
    *data = n < SIZE_MAX ? (char *)malloc(n + 1) : nullptr;
    if (!*data) return false;
    (*data)[n] = 0;
    return true;
}

void verify(Slot &slot, const char *compare, size_t compare_size, char **data,
            const CalcStorageReader *reader) {
    if (slot.state != SlotState::Candidate) return;
    char chunk[128];
    const uint32_t payload = pfs::size(slot.file) - HEADER_SIZE;
    if (data && !allocatePayload(data, payload)) {
        slot.state = SlotState::IoError;
        return;
    }
    if (reader && reader->consume) reader->consume(reader->user, nullptr, 0);
    bool matches = compare != nullptr && payload == compare_size;
    for (uint32_t remaining = payload; remaining > 0;) {
        uint32_t limit = reader ? reader->capacity : sizeof(chunk);
        const uint32_t count = data || remaining < limit ? remaining : limit;
        char *dst = data ? *data : reader ? reader->chunk : chunk;
        if (!readAll(slot.file, dst, count)) {
            slot.state = SlotState::IoError;
            return;
        }
        slot.hash = checksum(slot.hash, dst, count);
        if (reader && reader->consume) reader->consume(reader->user, dst, count);
        if (matches) matches = memcmp(compare + (payload - remaining), dst, count) == 0;
        remaining -= count;
    }
    slot.state = (slot.hash ^ UINT32_MAX) == slot.expected ? SlotState::Complete : SlotState::Invalid;
    slot.matches = slot.state == SlotState::Complete && matches;
}

bool preferAlternate(const Slot &primary, const Slot &alternate) {
    if (alternate.state != SlotState::Candidate) return false;
    if (primary.state != SlotState::Candidate) return true;
    const uint32_t distance = alternate.generation - primary.generation;
    return distance != 0 && distance < 0x80000000U;
}

struct Snapshots {
    Slot primary;
    Slot alternate;

    Slot &latest(const char *compare = nullptr, size_t size = 0, char **data = nullptr,
                 const CalcStorageReader *reader = nullptr) {
        const bool alt = preferAlternate(primary, alternate);
        Slot &first = alt ? alternate : primary;
        Slot &second = alt ? primary : alternate;
        verify(first, compare, size, data, reader);
        if (first.state == SlotState::Complete) return first;
        verify(second, compare, size, data, reader);
        return second.state == SlotState::Complete ? second : primary;
    }

    bool ioError() const {
        return primary.state == SlotState::IoError || alternate.state == SlotState::IoError;
    }
};

CalcLoadStatus loadSnapshot(const CalcStoragePaths &paths, size_t max_payload,
                            char **data, size_t *size, const CalcStorageReader *reader = nullptr) {
    using Result = CalcLoadStatus;
    Snapshots slots{inspect(paths.primary, max_payload, true),
                    inspect(paths.alternate, max_payload, false)};
    const bool missing = slots.primary.state == SlotState::Missing &&
                         slots.alternate.state == SlotState::Missing;
    Slot &selected = slots.latest(nullptr, 0, data, reader);
    Slot &unused = &selected == &slots.primary ? slots.alternate : slots.primary;
    if (!unused.close() || slots.ioError()) {
        selected.close();
        return Result::Failed;
    }
    if (selected.state != SlotState::Complete && selected.state != SlotState::Legacy) {
        if (!selected.close() || slots.ioError()) return Result::Failed;
        selected = inspect(paths.legacy_temp, max_payload, true);
        if (selected.state != SlotState::Legacy) {
            if (!selected.close()) return Result::Failed;
            return missing && selected.state == SlotState::Missing ? Result::Missing : Result::Failed;
        }
    }

    const bool legacy = selected.state == SlotState::Legacy;
    const uint32_t payload = pfs::size(selected.file) - (legacy ? 0 : HEADER_SIZE);
    bool ok = true;
    if (legacy) {
        ok = pfs::seek(selected.file, 0) == pfs::Status::Ok;
        if (data) {
            ok = ok && allocatePayload(data, payload) &&
                 (!payload || readAll(selected.file, *data, payload));
        } else {
            reader->consume(reader->user, nullptr, 0);
            for (uint32_t left = payload; ok && left;) {
                uint32_t n = left < reader->capacity ? left : reader->capacity;
                ok = readAll(selected.file, reader->chunk, n);
                if (ok) reader->consume(reader->user, reader->chunk, n);
                left -= n;
            }
        }
    }
    if (!selected.close() || !ok) return Result::Failed;
    if (size) *size = payload;
    return Result::Loaded;
}

} // namespace

CalcLoadStatus calcStorageStream(const CalcStoragePaths &paths,
                                 size_t limit, const CalcStorageReader &reader) {
    if (!reader.chunk || !reader.capacity || !reader.consume) return CalcLoadStatus::Failed;
    return loadSnapshot(paths, limit, nullptr, nullptr, &reader);
}

CalcLoadStatus calcStorageLoad(const CalcStoragePaths &paths, char *&data,
                               size_t capacity, size_t &size) {
    size = 0;
    data = nullptr;
    const auto status = loadSnapshot(paths, capacity, &data, &size);
    if (status != CalcLoadStatus::Loaded) {
        free(data);
        data = nullptr;
    }
    return status;
}

bool calcStorageSave(const CalcStoragePaths &paths, const char *data,
                     size_t size, size_t max_payload, char *scratch, uint32_t capacity) {
    if (size > max_payload || (size && !data)) return false;
    Snapshots slots{inspect(paths.primary, max_payload, true),
                    inspect(paths.alternate, max_payload, false)};
    const CalcStorageReader verifier{scratch, capacity, nullptr, nullptr};
    const Slot &selected = slots.latest(data, size, nullptr, scratch && capacity ? &verifier : nullptr);
    const bool primary_closed = slots.primary.close();
    if (!slots.alternate.close() || !primary_closed || slots.ioError()) return false;
    if (selected.matches) return true;

    const bool keep_primary = &selected == &slots.primary &&
        (selected.state == SlotState::Complete || selected.state == SlotState::Legacy);
    const char *path = keep_primary ? paths.alternate : paths.primary;
    const uint32_t generation = selected.state == SlotState::Complete ? selected.generation + 1 : 1;

    char header[HEADER_SIZE];
    memcpy(header, MAGIC, GENERATION_OFFSET);
    writeHex(header + GENERATION_OFFSET, generation);
    header[CHECKSUM_OFFSET - 1] = ' ';
    uint32_t hash = checksum(UINT32_MAX, header, CHECKSUM_OFFSET);
    hash = checksum(hash, data, size) ^ UINT32_MAX;
    writeHex(header + CHECKSUM_OFFSET, hash);
    header[HEADER_SIZE - 1] = '\n';

    pfs::File file{};
    if (pfs::open(file, path, pfs::OpenMode::WriteCreate) != pfs::Status::Ok) return false;
    const bool synced = writeAll(file, header, sizeof(header)) &&
                        (size == 0 || writeAll(file, data, static_cast<uint32_t>(size))) &&
                        pfs::sync(file) == pfs::Status::Ok;
    const pfs::Status closed = pfs::close(file);
    return synced && closed == pfs::Status::Ok;
}
