#include "archive.h"

#include <QFile>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <vector>

#include "external/7zip/C/7z.h"
#include "external/7zip/C/7zCrc.h"
#include "external/7zip/C/Xz.h"
#include "external/7zip/C/XzCrc64.h"
extern "C" {
#include "external/bzip2/bzlib.h"
}

static const std::size_t BLOCK = 1 << 18;
static const ISzAlloc allocator = {[](ISzAllocPtr, std::size_t size) { return size ? std::malloc(size) : nullptr; }, [](ISzAllocPtr, void *memory) { std::free(memory); }};

// needed by bzip2 without the standard output
extern "C" void bz_internal_error(int) { std::abort(); }

static bool isSoundBank(const QString &name) { return name.endsWith(".sf2", Qt::CaseInsensitive); }

// A tar file given piece by piece: the files are one after the other, each one after a header of 512 bytes
class TarReader
{
public:
    explicit TarReader(QFile &output) : output(output) {}

    bool read(const char *data, std::size_t size) // false if something is wrong
    {
        while (size > 0 && !isComplete)
        {
            if (remaining > 0) // in a file
            {
                const std::size_t count = std::size_t(std::min<std::uint64_t>(size, remaining));
                const std::size_t useful = std::size_t(std::min<std::uint64_t>(count, toWrite));
                if (useful > 0 && output.write(data, qint64(useful)) != qint64(useful)) return false;
                toWrite -= useful;
                if (isFound && toWrite == 0) isComplete = true;
                remaining -= count;
                data += count;
                size -= count;
                continue;
            }
            const std::size_t count = std::min(size, sizeof header - headerSize);
            std::memcpy(header + headerSize, data, count);
            headerSize += count;
            data += count;
            size -= count;
            if (headerSize < sizeof header) continue;
            headerSize = 0;
            if (header[0] == 0) continue; // the end
            if (std::memcmp(header + 257, "ustar", 5)) return false;
            std::uint64_t length = 0;
            for (int i = 124; i < 135; i++) if (header[i] >= '0' && header[i] <= '7') length = length * 8 + std::uint64_t(header[i] - '0');
            remaining = (length + 511) / 512 * 512;
            const bool isFile = header[156] == '0' || header[156] == 0;
            isFound = isFile && length > 0 && isSoundBank(QString::fromUtf8(header, qsizetype(strnlen(header, 100))));
            toWrite = isFound ? length : 0;
        }
        return true;
    }
    bool isComplete = false;

private:
    QFile &output;
    char header[512];
    std::size_t headerSize = 0;
    std::uint64_t remaining = 0, toWrite = 0;
    bool isFound = false;
};

static bool readBzip2(QFile &input, TarReader &tar, const std::atomic<bool> &isCancelled)
{
    std::vector<char> in(BLOCK), out(BLOCK);
    bz_stream stream = {};
    if (BZ2_bzDecompressInit(&stream, 0, 0) != BZ_OK) return false;
    bool isValid = true;
    while (isValid && !tar.isComplete && !isCancelled)
    {
        if (stream.avail_in == 0)
        {
            const qint64 size = input.read(in.data(), qint64(in.size()));
            if (size <= 0) break;
            stream.next_in = in.data();
            stream.avail_in = unsigned(size);
        }
        stream.next_out = out.data();
        stream.avail_out = unsigned(out.size());
        const int result = BZ2_bzDecompress(&stream);
        isValid = (result == BZ_OK || result == BZ_STREAM_END) && tar.read(out.data(), out.size() - stream.avail_out);
        if (result == BZ_STREAM_END) // some compressors write several streams
        {
            const bz_stream end = stream;
            BZ2_bzDecompressEnd(&stream);
            stream = {};
            if (BZ2_bzDecompressInit(&stream, 0, 0) != BZ_OK) return false;
            stream.next_in = end.next_in;
            stream.avail_in = end.avail_in;
        }
    }
    BZ2_bzDecompressEnd(&stream);
    return isValid && tar.isComplete;
}

static bool readXz(QFile &input, TarReader &tar, const std::atomic<bool> &isCancelled)
{
    std::vector<Byte> in(BLOCK), out(BLOCK);
    CXzUnpacker unpacker;
    XzUnpacker_Construct(&unpacker, &allocator);
    XzUnpacker_Init(&unpacker);
    SizeT position = 0, size = 0;
    bool isValid = true;
    while (isValid && !tar.isComplete && !isCancelled)
    {
        if (position == size)
        {
            const qint64 count = input.read(reinterpret_cast<char *>(in.data()), qint64(in.size()));
            if (count <= 0) break;
            position = 0;
            size = SizeT(count);
        }
        SizeT read = size - position, written = out.size();
        ECoderStatus status;
        isValid = XzUnpacker_Code(&unpacker, out.data(), &written, in.data() + position, &read, 0, CODER_FINISH_ANY, &status) == SZ_OK
                  && tar.read(reinterpret_cast<const char *>(out.data()), written);
        position += read;
        if (read == 0 && written == 0 && status != CODER_STATUS_NEEDS_MORE_INPUT) break; // no progress
    }
    XzUnpacker_Free(&unpacker);
    return isValid && tar.isComplete;
}

struct SeekableFile
{
    ISeekInStream functions; // first: LZMA gives back its address
    QFile *file;
};

static bool read7z(QFile &input, QFile &output)
{
    SeekableFile file;
    file.file = &input;
    file.functions.Read = [](ISeekInStreamPtr stream, void *data, std::size_t *size) -> SRes {
        const qint64 count = reinterpret_cast<const SeekableFile *>(stream)->file->read(static_cast<char *>(data), qint64(*size));
        *size = count < 0 ? 0 : std::size_t(count);
        return count < 0 ? SZ_ERROR_READ : SZ_OK;
    };
    file.functions.Seek = [](ISeekInStreamPtr stream, Int64 *position, ESzSeek origin) -> SRes {
        QFile *file = reinterpret_cast<const SeekableFile *>(stream)->file;
        const qint64 wanted = *position + (origin == SZ_SEEK_CUR ? file->pos() : origin == SZ_SEEK_END ? file->size() : 0);
        if (wanted < 0 || !file->seek(wanted)) return SZ_ERROR_READ;
        *position = wanted;
        return SZ_OK;
    };
    std::vector<Byte> buffer(BLOCK);
    CLookToRead2 look;
    LookToRead2_CreateVTable(&look, False);
    look.buf = buffer.data();
    look.bufSize = buffer.size();
    look.realStream = &file.functions;
    LookToRead2_INIT(&look)

    CSzArEx archive;
    SzArEx_Init(&archive);
    bool isWritten = false;
    if (SzArEx_Open(&archive, &look.vt, &allocator, &allocator) == SZ_OK)
    {
        for (UInt32 i = 0; i < archive.NumFiles && !isWritten; i++)
        {
            if (SzArEx_IsDir(&archive, i)) continue;
            std::vector<UInt16> name(SzArEx_GetFileNameUtf16(&archive, i, nullptr));
            SzArEx_GetFileNameUtf16(&archive, i, name.data());
            if (!isSoundBank(QString::fromUtf16(reinterpret_cast<const char16_t *>(name.data())))) continue;
            UInt32 block = UInt32(-1);
            Byte *content = nullptr; // the whole archive, in memory
            std::size_t contentSize = 0, offset = 0, size = 0;
            if (SzArEx_Extract(&archive, &look.vt, i, &block, &content, &contentSize, &offset, &size, &allocator, &allocator) != SZ_OK) size = 0;
            isWritten = size > 0 && output.write(reinterpret_cast<const char *>(content + offset), qint64(size)) == qint64(size);
            ISzAlloc_Free(&allocator, content);
            break;
        }
    }
    SzArEx_Free(&archive, &allocator);
    return isWritten;
}

bool extractSoundBank(const QString &archive, const QString &output, const std::atomic<bool> &isCancelled)
{
    static const bool areTablesReady = []() { CrcGenerateTable(); Crc64GenerateTable(); return true; }();
    (void)areTablesReady;
    QFile input(archive), result(output);
    if (!input.open(QIODevice::ReadOnly) || !result.open(QIODevice::WriteOnly)) return false;
    const QByteArray beginning = input.peek(6);
    TarReader tar(result);
    bool isRead = false;
    if (beginning.startsWith("BZh")) isRead = readBzip2(input, tar, isCancelled);
    else if (beginning.startsWith("\xFD" "7zXZ")) isRead = readXz(input, tar, isCancelled);
    else if (beginning.startsWith("7z\xBC\xAF\x27\x1C")) isRead = read7z(input, result);
    isRead = isRead && !isCancelled && result.flush();
    result.close();
    if (!isRead) result.remove();
    return isRead;
}
