// The files that contain the XML of a Guitar Pro score: a small file system (version 6), or a ZIP archive (7 and 8)
#include "guitarproscore.h"

#include <QtEndian>

#include <algorithm>

using namespace GuitarPro;

static const int maxSize = 200'000'000; // once decompressed

static quint32 number(const QByteArray &data, qint64 position, int bytes)
{
    if (position < 0 || position + bytes > data.size()) throw Error("unexpected end");
    quint32 value = 0;
    for (int i = bytes - 1; i >= 0; i--) value = value << 8 | uchar(data[position + i]);
    return value;
}

// ---- Version 6 ----

static QByteArray decompressBlock(const QByteArray &data)
{
    const quint32 size = number(data, 4, 4);
    if (size > quint32(maxSize)) throw Error("too big");
    qint64 position = 8 * 8; // in bits, the highest of each byte first
    const auto bit = [&]() -> int {
        if (position / 8 >= data.size()) throw Error("unexpected end");
        const int value = uchar(data[position / 8]) >> (7 - position % 8) & 1;
        position++;
        return value;
    };
    const auto bits = [&](int count) { int value = 0; while (count--) value = value << 1 | bit(); return value; };
    const auto reversedBits = [&](int count) { int value = 0; for (int i = 0; i < count; i++) value |= bit() << i; return value; };

    QByteArray result;
    while (quint32(result.size()) < size && position / 8 < data.size() - 1)
    {
        if (bit()) // copy something already read
        {
            const int wordSize = bits(4);
            const int offset = reversedBits(wordSize), length = std::min(offset, reversedBits(wordSize));
            if (offset > result.size()) throw Error("wrong offset");
            result += result.mid(result.size() - offset, length);
        }
        else for (int i = reversedBits(2); i > 0; i--) result += char(bits(8));
    }
    return result;
}

QByteArray GuitarPro::xmlOfContainer(const QByteArray &file)
{
    const QByteArray data = (file.startsWith("BCFZ") ? decompressBlock(file) : file).mid(4);
    const qint64 sector = 0x1000;
    for (qint64 entry = sector; entry + 0x98 <= data.size(); entry += sector)
    {
        if (number(data, entry, 4) != 2) continue; // not a file
        const QByteArray name = data.mid(entry + 4, 127);
        if (name.left(name.indexOf('\0')) != "score.gpif") continue;
        const quint32 size = number(data, entry + 0x8c, 4);
        QByteArray content;
        for (qint64 pointer = entry + 0x94; content.size() < size; pointer += 4)
        {
            const quint32 index = number(data, pointer, 4);
            if (index == 0 || index * sector >= data.size()) break;
            content += data.mid(index * sector, sector);
        }
        return content.left(size);
    }
    throw Error("no score");
}

// ---- Versions 7 and 8 ----

namespace {
// Decompress the "deflate" format, RFC 1951
class Inflate
{
public:
    explicit Inflate(const QByteArray &data) : data(data) {}
    QByteArray read()
    {
        bool isLast = false;
        while (!isLast)
        {
            isLast = bits(1);
            switch (bits(2))
            {
                case 0: readStored(); break;
                case 1: readFixed(); break;
                case 2: readDynamic(); break;
                default: throw Error("wrong block");
            }
        }
        return result;
    }

private:
    struct Codes { int counts[16] = {}; std::vector<int> symbols; };

    int bits(int count)
    {
        while (bitCount < count)
        {
            if (position >= data.size()) throw Error("unexpected end");
            buffer |= quint64(uchar(data[position++])) << bitCount;
            bitCount += 8;
        }
        const int value = int(buffer & ((quint64(1) << count) - 1));
        buffer >>= count;
        bitCount -= count;
        return value;
    }
    static Codes codes(const int *lengths, int number)
    {
        Codes codes;
        for (int i = 0; i < number; i++) codes.counts[lengths[i]]++;
        codes.counts[0] = 0;
        int offsets[16] = {};
        for (int i = 1; i < 15; i++) offsets[i + 1] = offsets[i] + codes.counts[i];
        codes.symbols.resize(number);
        for (int i = 0; i < number; i++) if (lengths[i]) codes.symbols[offsets[lengths[i]]++] = i;
        return codes;
    }
    int symbol(const Codes &codes)
    {
        int code = 0, first = 0, index = 0;
        for (int length = 1; length < 16; length++)
        {
            code |= bits(1);
            const int count = codes.counts[length];
            if (code - count < first) return codes.symbols.at(index + code - first);
            index += count;
            first = (first + count) << 1;
            code <<= 1;
        }
        throw Error("wrong code");
    }
    void readStored()
    {
        buffer = 0; // up to the next byte
        bitCount = 0;
        const int size = int(number(data, position, 2));
        position += 4;
        if (position + size > data.size()) throw Error("unexpected end");
        result += data.mid(position, size);
        position += size;
    }
    void readFixed()
    {
        int lengths[288], distances[30];
        for (int i = 0; i < 288; i++) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        std::fill(distances, distances + 30, 5);
        readBlock(codes(lengths, 288), codes(distances, 30));
    }
    void readDynamic()
    {
        static const int order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int literals = bits(5) + 257, distances = bits(5) + 1, number = bits(4) + 4;
        int lengths[320] = {};
        for (int i = 0; i < number; i++) lengths[order[i]] = bits(3);
        const Codes lengthCodes = codes(lengths, 19);
        std::fill(lengths, lengths + 320, 0);
        for (int i = 0; i < literals + distances;)
        {
            const int next = symbol(lengthCodes);
            if (next < 16) { lengths[i++] = next; continue; }
            if (next == 16 && i == 0) throw Error("wrong length");
            const int value = next == 16 ? lengths[i - 1] : 0;
            const int repeat = next == 16 ? 3 + bits(2) : next == 17 ? 3 + bits(3) : 11 + bits(7);
            if (i + repeat > literals + distances) throw Error("wrong length");
            std::fill(lengths + i, lengths + i + repeat, value);
            i += repeat;
        }
        readBlock(codes(lengths, literals), codes(lengths + literals, distances));
    }
    void readBlock(const Codes &literals, const Codes &distances)
    {
        static const int lengthBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static const int lengthBits[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const int distanceBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static const int distanceBits[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        while (true)
        {
            int next = symbol(literals);
            if (next == 256) return;
            if (result.size() > maxSize) throw Error("too big");
            if (next < 256) { result += char(next); continue; }
            next -= 257;
            if (next >= 29) throw Error("wrong length");
            const int length = lengthBase[next] + bits(lengthBits[next]);
            const int code = symbol(distances);
            if (code >= 30) throw Error("wrong distance");
            const int distance = distanceBase[code] + bits(distanceBits[code]);
            if (distance > result.size()) throw Error("wrong distance");
            for (int i = 0; i < length; i++) result += char(result[result.size() - distance]);
        }
    }

    const QByteArray data;
    qint64 position = 0;
    quint64 buffer = 0;
    int bitCount = 0;
    QByteArray result;
};
}

QByteArray GuitarPro::xmlOfArchive(const QByteArray &data)
{
    const qsizetype end = data.lastIndexOf("PK\x05\x06");
    if (end < 0) throw Error("not an archive");
    const int files = int(number(data, end + 10, 2));
    qint64 entry = number(data, end + 16, 4);
    for (int i = 0; i < files; i++)
    {
        if (number(data, entry, 4) != 0x02014b50) break;
        const int method = int(number(data, entry + 10, 2));
        const qint64 size = number(data, entry + 20, 4), nameSize = number(data, entry + 28, 2);
        if (data.mid(entry + 46, nameSize) == "Content/score.gpif")
        {
            const qint64 local = number(data, entry + 42, 4);
            const qint64 begin = local + 30 + number(data, local + 26, 2) + number(data, local + 28, 2);
            if (begin + size > data.size()) throw Error("unexpected end");
            const QByteArray content = data.mid(begin, size);
            if (method == 0) return content;
            if (method == 8) return Inflate(content).read();
            throw Error("unknown compression");
        }
        entry += 46 + nameSize + number(data, entry + 30, 2) + number(data, entry + 32, 2);
    }
    throw Error("no score");
}
