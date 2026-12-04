#include "core/Zip.h"

#include <QFile>

#include <cstring>

namespace mt::zip {

// ---------------------------------------------------------------------------
// Décompression DEFLATE (d'après l'algorithme de référence « puff » de Mark Adler)
// ---------------------------------------------------------------------------
namespace {

constexpr int kMaxBits = 15;

struct Bits
{
    const uchar *data;
    qsizetype size;
    qsizetype pos = 0;
    quint32 buffer = 0;
    int count = 0;
    bool error = false;

    int get(int need)
    {
        quint32 v = buffer;
        while (count < need) {
            if (pos >= size) {
                error = true;
                return 0;
            }
            v |= quint32(data[pos++]) << count;
            count += 8;
        }
        buffer = v >> need;
        count -= need;
        return int(v & ((1u << need) - 1));
    }
};

struct Huffman
{
    short count[kMaxBits + 1];
    short symbol[320];
};

// Construit une table de Huffman canonique ; renvoie 0 si complète, > 0 si incomplète, < 0 si invalide.
int build(Huffman &h, const short *length, int n)
{
    std::memset(h.count, 0, sizeof h.count);
    for (int s = 0; s < n; ++s)
        h.count[length[s]]++;
    if (h.count[0] == n)
        return 0;
    int left = 1;
    for (int len = 1; len <= kMaxBits; ++len) {
        left <<= 1;
        left -= h.count[len];
        if (left < 0)
            return left;
    }
    short offs[kMaxBits + 1];
    offs[1] = 0;
    for (int len = 1; len < kMaxBits; ++len)
        offs[len + 1] = short(offs[len] + h.count[len]);
    for (int s = 0; s < n; ++s)
        if (length[s] != 0)
            h.symbol[offs[length[s]]++] = short(s);
    return left;
}

int decode(Bits &b, const Huffman &h)
{
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= kMaxBits; ++len) {
        code |= b.get(1);
        if (b.error)
            return -1;
        const int count = h.count[len];
        if (code - count < first)
            return h.symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

const short kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                            35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const short kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
                             3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const short kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129,
                             193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097,
                             6145, 8193, 12289, 16385, 24577};
const short kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6,
                              6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

bool codes(Bits &b, QByteArray &out, const Huffman &lencode, const Huffman &distcode)
{
    for (;;) {
        int symbol = decode(b, lencode);
        if (symbol < 0)
            return false;
        if (symbol < 256) {
            out.append(char(symbol));
        } else if (symbol == 256) {
            return true;
        } else {
            symbol -= 257;
            if (symbol >= 29)
                return false;
            const int len = kLenBase[symbol] + b.get(kLenExtra[symbol]);
            const int ds = decode(b, distcode);
            if (ds < 0 || ds >= 30)
                return false;
            const int dist = kDistBase[ds] + b.get(kDistExtra[ds]);
            if (b.error || dist > out.size())
                return false;
            const qsizetype from = out.size() - dist;
            for (int i = 0; i < len; ++i)
                out.append(out.at(from + i));
        }
    }
}

bool stored(Bits &b, QByteArray &out)
{
    b.buffer = 0;
    b.count = 0;
    if (b.pos + 4 > b.size)
        return false;
    const int len = b.data[b.pos] | (b.data[b.pos + 1] << 8);
    const int nlen = b.data[b.pos + 2] | (b.data[b.pos + 3] << 8);
    b.pos += 4;
    if (len != (~nlen & 0xffff) || b.pos + len > b.size)
        return false;
    out.append(reinterpret_cast<const char *>(b.data + b.pos), len);
    b.pos += len;
    return true;
}

bool fixedBlock(Bits &b, QByteArray &out)
{
    static Huffman lencode, distcode;
    static bool ready = false;
    if (!ready) {
        short lengths[288];
        int s = 0;
        for (; s < 144; ++s) lengths[s] = 8;
        for (; s < 256; ++s) lengths[s] = 9;
        for (; s < 280; ++s) lengths[s] = 7;
        for (; s < 288; ++s) lengths[s] = 8;
        build(lencode, lengths, 288);
        for (s = 0; s < 30; ++s) lengths[s] = 5;
        build(distcode, lengths, 30);
        ready = true;
    }
    return codes(b, out, lencode, distcode);
}

bool dynamicBlock(Bits &b, QByteArray &out)
{
    static const short order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    short lengths[320];
    const int nlen = b.get(5) + 257;
    const int ndist = b.get(5) + 1;
    const int ncode = b.get(4) + 4;
    if (b.error || nlen > 286 || ndist > 30)
        return false;
    int index = 0;
    for (; index < ncode; ++index)
        lengths[order[index]] = short(b.get(3));
    for (; index < 19; ++index)
        lengths[order[index]] = 0;
    Huffman lencode, distcode;
    if (build(lencode, lengths, 19) != 0)
        return false;
    index = 0;
    while (index < nlen + ndist) {
        int symbol = decode(b, lencode);
        if (symbol < 0)
            return false;
        if (symbol < 16) {
            lengths[index++] = short(symbol);
            continue;
        }
        short len = 0;
        if (symbol == 16) {
            if (index == 0)
                return false;
            len = lengths[index - 1];
            symbol = 3 + b.get(2);
        } else if (symbol == 17) {
            symbol = 3 + b.get(3);
        } else {
            symbol = 11 + b.get(7);
        }
        if (index + symbol > nlen + ndist)
            return false;
        while (symbol--)
            lengths[index++] = len;
    }
    if (lengths[256] == 0)
        return false;
    const int err = build(lencode, lengths, nlen);
    if (err < 0 || (err > 0 && nlen - lencode.count[0] != 1))
        return false;
    const int derr = build(distcode, lengths + nlen, ndist);
    if (derr < 0 || (derr > 0 && ndist - distcode.count[0] != 1))
        return false;
    return codes(b, out, lencode, distcode);
}

quint16 u16(const QByteArray &d, qsizetype at)
{
    return quint16(uchar(d[at]) | (uchar(d[at + 1]) << 8));
}

quint32 u32(const QByteArray &d, qsizetype at)
{
    return quint32(uchar(d[at])) | (quint32(uchar(d[at + 1])) << 8) | (quint32(uchar(d[at + 2])) << 16)
           | (quint32(uchar(d[at + 3])) << 24);
}

void put16(QByteArray &d, quint16 v)
{
    d.append(char(v & 0xff));
    d.append(char(v >> 8));
}

void put32(QByteArray &d, quint32 v)
{
    for (int i = 0; i < 4; ++i)
        d.append(char((v >> (8 * i)) & 0xff));
}

quint32 crc32(const QByteArray &data)
{
    static quint32 table[256];
    static bool ready = false;
    if (!ready) {
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k)
                c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        ready = true;
    }
    quint32 c = 0xFFFFFFFFu;
    for (char ch : data)
        c = table[(c ^ uchar(ch)) & 0xff] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

} // namespace

QByteArray inflate(const QByteArray &raw, bool *ok)
{
    Bits b{reinterpret_cast<const uchar *>(raw.constData()), raw.size()};
    QByteArray out;
    out.reserve(raw.size() * 3);
    bool good = true;
    int last = 0;
    do {
        last = b.get(1);
        const int type = b.get(2);
        if (b.error) {
            good = false;
            break;
        }
        if (type == 0)
            good = stored(b, out);
        else if (type == 1)
            good = fixedBlock(b, out);
        else if (type == 2)
            good = dynamicBlock(b, out);
        else
            good = false;
        if (b.error)
            good = false;
    } while (good && !last);
    if (ok)
        *ok = good;
    return good ? out : QByteArray();
}

// ---------------------------------------------------------------------------
// Archive
// ---------------------------------------------------------------------------

bool Reader::open(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 512ll * 1024 * 1024)
        return setData({});
    return setData(f.readAll());
}

bool Reader::setData(const QByteArray &data)
{
    m_data = data;
    m_entries.clear();
    m_order.clear();
    m_valid = false;
    // Fin du répertoire central : signature PK\5\6 dans les 64 derniers Kio.
    const qsizetype minEnd = 22;
    if (m_data.size() < minEnd)
        return false;
    qsizetype eocd = -1;
    for (qsizetype i = m_data.size() - minEnd; i >= qMax<qsizetype>(0, m_data.size() - 65557); --i) {
        if (u32(m_data, i) == 0x06054b50u) {
            eocd = i;
            break;
        }
    }
    if (eocd < 0)
        return false;
    const int count = u16(m_data, eocd + 10);
    qsizetype p = u32(m_data, eocd + 16);
    for (int i = 0; i < count; ++i) {
        if (p + 46 > m_data.size() || u32(m_data, p) != 0x02014b50u)
            return false;
        Entry e;
        const quint16 flags = u16(m_data, p + 8);
        e.method = u16(m_data, p + 10);
        e.compressedSize = u32(m_data, p + 20);
        e.size = u32(m_data, p + 24);
        const int nameLen = u16(m_data, p + 28);
        const int extraLen = u16(m_data, p + 30);
        const int commentLen = u16(m_data, p + 32);
        e.localOffset = u32(m_data, p + 42);
        if (p + 46 + nameLen > m_data.size())
            return false;
        const QByteArray rawName = m_data.mid(p + 46, nameLen);
        const QString name = (flags & 0x800) ? QString::fromUtf8(rawName) : QString::fromLatin1(rawName);
        if (!m_entries.contains(name))
            m_order << name;
        m_entries.insert(name, e);
        p += 46 + nameLen + extraLen + commentLen;
    }
    m_valid = true;
    return true;
}

QByteArray Reader::read(const QString &name) const
{
    const auto it = m_entries.constFind(name);
    if (it == m_entries.cend())
        return {};
    const Entry &e = it.value();
    const qsizetype p = e.localOffset;
    if (p + 30 > m_data.size() || u32(m_data, p) != 0x04034b50u)
        return {};
    const qsizetype start = p + 30 + u16(m_data, p + 26) + u16(m_data, p + 28);
    if (start + qsizetype(e.compressedSize) > m_data.size())
        return {};
    const QByteArray payload = m_data.mid(start, e.compressedSize);
    if (e.method == 0)
        return payload;
    if (e.method == 8) {
        bool ok = false;
        QByteArray out = inflate(payload, &ok);
        return ok ? out : QByteArray();
    }
    return {};
}

QByteArray createStored(const QVector<QPair<QString, QByteArray>> &files)
{
    QByteArray out, central;
    for (const auto &[name, data] : files) {
        const QByteArray n = name.toUtf8();
        const quint32 crc = crc32(data);
        const quint32 offset = quint32(out.size());
        put32(out, 0x04034b50u);
        put16(out, 20);
        put16(out, 0x800);
        put16(out, 0);
        put16(out, 0);
        put16(out, 0x21);
        put32(out, crc);
        put32(out, quint32(data.size()));
        put32(out, quint32(data.size()));
        put16(out, quint16(n.size()));
        put16(out, 0);
        out += n;
        out += data;

        put32(central, 0x02014b50u);
        put16(central, 20);
        put16(central, 20);
        put16(central, 0x800);
        put16(central, 0);
        put16(central, 0);
        put16(central, 0x21);
        put32(central, crc);
        put32(central, quint32(data.size()));
        put32(central, quint32(data.size()));
        put16(central, quint16(n.size()));
        put16(central, 0);
        put16(central, 0);
        put16(central, 0);
        put16(central, 0);
        put32(central, 0);
        put32(central, offset);
        central += n;
    }
    const quint32 cdOffset = quint32(out.size());
    out += central;
    put32(out, 0x06054b50u);
    put16(out, 0);
    put16(out, 0);
    put16(out, quint16(files.size()));
    put16(out, quint16(files.size()));
    put32(out, quint32(central.size()));
    put32(out, cdOffset);
    put16(out, 0);
    return out;
}

} // namespace mt::zip
