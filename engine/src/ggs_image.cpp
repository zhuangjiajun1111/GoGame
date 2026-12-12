// 图片解码：PNG（含 inflate 实现）/ BMP / TGA
#include "ggs_gfx.h"
#include <cstring>
#include <cstdio>

namespace {

// ---------------- DEFLATE (RFC1951) ----------------
struct BitIn {
    const unsigned char* in;
    size_t len, pos;
    unsigned buf;
    int cnt;
    bool err;
    BitIn(const unsigned char* d, size_t n) : in(d), len(n), pos(0), buf(0), cnt(0), err(false) {}
};

unsigned getBits(BitIn& s, int n) {
    while (s.cnt < n) {
        if (s.pos >= s.len) { s.err = true; return 0; }
        s.buf |= (unsigned)s.in[s.pos++] << s.cnt;
        s.cnt += 8;
    }
    unsigned v = s.buf & ((1u << n) - 1);
    s.buf >>= n;
    s.cnt -= n;
    return v;
}

struct Huff {
    unsigned short count[16];
    unsigned short symbol[320];
};

void buildHuff(Huff& h, const unsigned char* lens, int n) {
    for (int i = 0; i < 16; i++) h.count[i] = 0;
    for (int i = 0; i < n; i++) h.count[lens[i]]++;
    h.count[0] = 0;
    unsigned short offs[16];
    offs[1] = 0;
    for (int i = 1; i < 15; i++) offs[i + 1] = (unsigned short)(offs[i] + h.count[i]);
    for (int i = 0; i < n; i++) if (lens[i]) h.symbol[offs[lens[i]]++] = (unsigned short)i;
}

int decodeSym(BitIn& s, const Huff& h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; len++) {
        code |= (int)getBits(s, 1);
        int count = h.count[len];
        if (code - first < count) return h.symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    s.err = true;
    return -1;
}

const int LBASE[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const int LEXT[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const int DBASE[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const int DEXT[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

bool inflateRaw(const unsigned char* in, size_t n, std::vector<unsigned char>& out) {
    BitIn s(in, n);
    Huff lit, dist;
    bool fixedBuilt = false;
    int final = 0;
    while (!final && !s.err) {
        final = (int)getBits(s, 1);
        int type = (int)getBits(s, 2);
        if (type == 0) {
            s.buf = 0; s.cnt = 0;
            if (s.pos + 4 > s.len) { s.err = true; break; }
            unsigned len = s.in[s.pos] | (s.in[s.pos + 1] << 8);
            s.pos += 4;
            if (s.pos + len > s.len) { s.err = true; break; }
            for (unsigned i = 0; i < len; i++) out.push_back(s.in[s.pos + i]);
            s.pos += len;
            continue;
        }
        if (type == 3) { s.err = true; break; }
        if (type == 1) {
            if (!fixedBuilt) {
                unsigned char lens[288];
                int i = 0;
                for (; i < 144; i++) lens[i] = 8;
                for (; i < 256; i++) lens[i] = 9;
                for (; i < 280; i++) lens[i] = 7;
                for (; i < 288; i++) lens[i] = 8;
                buildHuff(lit, lens, 288);
                unsigned char dl[30];
                for (i = 0; i < 30; i++) dl[i] = 5;
                buildHuff(dist, dl, 30);
                fixedBuilt = true;
            }
        } else {
            int hlit = (int)getBits(s, 5) + 257;
            int hdist = (int)getBits(s, 5) + 1;
            int hclen = (int)getBits(s, 4) + 4;
            static const int ORD[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            unsigned char cl[19];
            memset(cl, 0, sizeof(cl));
            for (int i = 0; i < hclen; i++) cl[ORD[i]] = (unsigned char)getBits(s, 3);
            Huff clh;
            buildHuff(clh, cl, 19);
            unsigned char lens[320];
            memset(lens, 0, sizeof(lens));
            int i = 0;
            while (i < hlit + hdist && !s.err) {
                int sym = decodeSym(s, clh);
                if (sym < 0) { s.err = true; break; }
                if (sym < 16) { lens[i++] = (unsigned char)sym; }
                else if (sym == 16) {
                    if (i == 0) { s.err = true; break; }
                    unsigned char prev = lens[i - 1];
                    int rep = 3 + (int)getBits(s, 2);
                    while (rep-- && i < hlit + hdist) lens[i++] = prev;
                } else if (sym == 17) {
                    int rep = 3 + (int)getBits(s, 3);
                    while (rep-- && i < hlit + hdist) lens[i++] = 0;
                } else {
                    int rep = 11 + (int)getBits(s, 7);
                    while (rep-- && i < hlit + hdist) lens[i++] = 0;
                }
            }
            buildHuff(lit, lens, hlit);
            buildHuff(dist, lens + hlit, hdist);
        }
        // LZ77
        for (;;) {
            int sym = decodeSym(s, lit);
            if (sym < 0) { s.err = true; break; }
            if (sym < 256) { out.push_back((unsigned char)sym); continue; }
            if (sym == 256) break;
            sym -= 257;
            if (sym >= 29) { s.err = true; break; }
            int len = LBASE[sym] + (int)getBits(s, LEXT[sym]);
            int ds = decodeSym(s, dist);
            if (ds < 0 || ds >= 30) { s.err = true; break; }
            int d = DBASE[ds] + (int)getBits(s, DEXT[ds]);
            if (d > (int)out.size()) { s.err = true; break; }
            size_t start = out.size() - d;
            for (int k = 0; k < len; k++) out.push_back(out[start + k]);
        }
    }
    return !s.err;
}

unsigned read32be(const unsigned char* p) {
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) | ((unsigned)p[2] << 8) | p[3];
}
unsigned read32le(const unsigned char* p) {
    return ((unsigned)p[3] << 24) | ((unsigned)p[2] << 16) | ((unsigned)p[1] << 8) | p[0];
}
unsigned read16le(const unsigned char* p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }

int paeth(int a, int b, int c) {
    int p = a + b - c;
    int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

} // namespace

bool ggsPngDecode(const unsigned char* data, size_t n, Image& out) {
    static const unsigned char sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (n < 8 || memcmp(data, sig, 8) != 0) return false;
    size_t p = 8;
    int w = 0, h = 0, depth = 0, ctype = 0, interlace = 0;
    std::vector<unsigned char> idat;
    std::vector<unsigned char> palette;
    std::vector<unsigned char> trns;
    while (p + 8 <= n) {
        unsigned len = read32be(data + p);
        std::string type((const char*)data + p + 4, 4);
        size_t dpos = p + 8;
        if (dpos + len > n) break;
        if (type == "IHDR" && len >= 13) {
            w = (int)read32be(data + dpos);
            h = (int)read32be(data + dpos + 4);
            depth = data[dpos + 8];
            ctype = data[dpos + 9];
            interlace = data[dpos + 12];
        } else if (type == "PLTE") {
            palette.assign(data + dpos, data + dpos + len);
        } else if (type == "tRNS") {
            trns.assign(data + dpos, data + dpos + len);
        } else if (type == "IDAT") {
            idat.insert(idat.end(), data + dpos, data + dpos + len);
        } else if (type == "IEND") break;
        p = dpos + len + 4;
    }
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return false;
    if (interlace != 0) return false;
    if (depth != 8) return false;

    int channels = 1;
    if (ctype == 2) channels = 3;
    else if (ctype == 3) channels = 1;
    else if (ctype == 4) channels = 2;
    else if (ctype == 6) channels = 4;
    else if (ctype != 0) return false;

    if (idat.size() < 3) return false;
    std::vector<unsigned char> raw;
    raw.reserve((size_t)w * h * 4 + 1024);
    if (!inflateRaw(idat.data() + 2, idat.size() - 2, raw)) return false;

    int stride = w * channels;
    if (raw.size() < (size_t)(stride + 1) * h) return false;

    std::vector<unsigned char> img((size_t)stride * h);
    int bpp = channels;
    for (int y = 0; y < h; y++) {
        int ft = raw[(size_t)y * (stride + 1)];
        const unsigned char* src = &raw[(size_t)y * (stride + 1) + 1];
        unsigned char* dst = &img[(size_t)y * stride];
        const unsigned char* prev = (y > 0) ? &img[(size_t)(y - 1) * stride] : 0;
        for (int x = 0; x < stride; x++) {
            int a = (x >= bpp) ? dst[x - bpp] : 0;
            int b = prev ? prev[x] : 0;
            int c = (prev && x >= bpp) ? prev[x - bpp] : 0;
            int v = src[x];
            switch (ft) {
                case 0: break;
                case 1: v += a; break;
                case 2: v += b; break;
                case 3: v += (a + b) / 2; break;
                case 4: v += paeth(a, b, c); break;
                default: return false;
            }
            dst[x] = (unsigned char)(v & 255);
        }
    }

    out.w = w; out.h = h;
    out.px.assign((size_t)w * h, 0);
    for (int y = 0; y < h; y++) {
        const unsigned char* s = &img[(size_t)y * stride];
        for (int x = 0; x < w; x++) {
            int r = 0, g = 0, b = 0, a = 255;
            if (ctype == 0) { r = g = b = s[x]; }
            else if (ctype == 2) { r = s[x * 3]; g = s[x * 3 + 1]; b = s[x * 3 + 2]; }
            else if (ctype == 3) {
                int i = s[x];
                if ((size_t)(i * 3 + 2) < palette.size()) {
                    r = palette[i * 3]; g = palette[i * 3 + 1]; b = palette[i * 3 + 2];
                }
                if (i < (int)trns.size()) a = trns[i];
            } else if (ctype == 4) { r = g = b = s[x * 2]; a = s[x * 2 + 1]; }
            else { r = s[x * 4]; g = s[x * 4 + 1]; b = s[x * 4 + 2]; a = s[x * 4 + 3]; }
            out.px[(size_t)y * w + x] = rgba(r, g, b, a);
        }
    }
    return true;
}

static bool bmpDecode(const unsigned char* d, size_t n, Image& out) {
    if (n < 54 || d[0] != 'B' || d[1] != 'M') return false;
    unsigned dataOff = read32le(d + 10);
    unsigned hdrSize = read32le(d + 14);
    int w = (int)read32le(d + 18);
    int h = (int)read32le(d + 22);
    int bpp = (int)read16le(d + 28);
    unsigned comp = read32le(d + 30);
    if (hdrSize < 40 || comp != 0 || (bpp != 24 && bpp != 32)) return false;
    bool bottomUp = true;
    if (h < 0) { h = -h; bottomUp = false; }
    int rowSize = ((w * bpp / 8) + 3) & ~3;
    if (dataOff + (unsigned)rowSize * h > n) return false;
    out.w = w; out.h = h;
    out.px.assign((size_t)w * h, 0);
    for (int y = 0; y < h; y++) {
        int sy = bottomUp ? (h - 1 - y) : y;
        const unsigned char* s = d + dataOff + (size_t)sy * rowSize;
        for (int x = 0; x < w; x++) {
            int b = s[x * (bpp / 8)], g = s[x * (bpp / 8) + 1], r = s[x * (bpp / 8) + 2];
            int a = (bpp == 32) ? s[x * 4 + 3] : 255;
            out.px[(size_t)y * w + x] = rgba(r, g, b, a);
        }
    }
    return true;
}

static bool tgaDecode(const unsigned char* d, size_t n, Image& out) {
    if (n < 18) return false;
    int idLen = d[0], ctype = d[2];
    if (ctype != 2 && ctype != 3) return false;
    int w = read16le(d + 12), h = read16le(d + 14);
    int bpp = d[16];
    if (w <= 0 || h <= 0 || (bpp != 24 && bpp != 32 && bpp != 8)) return false;
    size_t p = 18 + idLen;
    int bytes = bpp / 8;
    if (p + (size_t)w * h * bytes > n) return false;
    out.w = w; out.h = h;
    out.px.assign((size_t)w * h, 0);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const unsigned char* s = d + p + ((size_t)y * w + x) * bytes;
            int b = s[0], g = bytes > 1 ? s[1] : s[0], r = bytes > 2 ? s[2] : s[0];
            int a = (bytes == 4) ? s[3] : 255;
            out.px[(size_t)y * w + x] = rgba(r, g, b, a);
        }
    }
    return true;
}

bool (*ggsFileReader)(const std::string& path, std::string& out) = 0;

static bool readFileAll(const std::string& path, std::vector<unsigned char>& data) {
    if (ggsFileReader) {
        std::string s;
        if (ggsFileReader(path, s)) { data.assign(s.begin(), s.end()); return true; }
    }
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0) { fclose(f); return false; }
    data.resize((size_t)sz);
    size_t rd = fread(&data[0], 1, (size_t)sz, f);
    fclose(f);
    return rd == (size_t)sz;
}

Image* ggsLoadImageFile(const std::string& path) {
    std::vector<unsigned char> data;
    if (!readFileAll(path, data)) return 0;
    Image* img = new Image();
    img->path = path;
    bool ok = false;
    if (data.size() > 8 && data[0] == 137 && data[1] == 'P') ok = ggsPngDecode(&data[0], data.size(), *img);
    else if (data.size() > 2 && data[0] == 'B' && data[1] == 'M') ok = bmpDecode(&data[0], data.size(), *img);
    else ok = tgaDecode(&data[0], data.size(), *img);
    if (!ok) { delete img; return 0; }
    return img;
}

// ---------------- PNG 写出（不压缩，仅用于截图/调试） ----------------
static void put32be(std::string& o, unsigned v) {
    o += (char)((v >> 24) & 255); o += (char)((v >> 16) & 255); o += (char)((v >> 8) & 255); o += (char)(v & 255);
}
static unsigned crc32of(const unsigned char* d, size_t n) {
    static unsigned table[256];
    static bool init = false;
    if (!init) {
        for (unsigned i = 0; i < 256; i++) {
            unsigned c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        init = true;
    }
    unsigned c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) c = table[(c ^ d[i]) & 255] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
static void pngChunk(std::string& out, const char* type, const std::string& data) {
    put32be(out, (unsigned)data.size());
    std::string body(type, 4);
    body += data;
    out += body;
    put32be(out, crc32of((const unsigned char*)body.data(), body.size()));
}

bool ggsPngEncodeFile(const std::string& path, const Framebuffer& fb) {
    std::string raw;
    raw.reserve((size_t)fb.w * fb.h * 4 + fb.h);
    for (int y = 0; y < fb.h; y++) {
        raw += (char)0;
        for (int x = 0; x < fb.w; x++) {
            uint32_t c = fb.px[(size_t)y * fb.w + x];
            raw += (char)colR(c); raw += (char)colG(c); raw += (char)colB(c); raw += (char)255;
        }
    }
    // zlib 存储块
    std::string z;
    z += (char)0x78; z += (char)0x01;
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t n = raw.size() - pos;
        if (n > 65535) n = 65535;
        bool last = (pos + n >= raw.size());
        z += (char)(last ? 1 : 0);
        z += (char)(n & 255); z += (char)((n >> 8) & 255);
        z += (char)(~n & 255); z += (char)((~n >> 8) & 255);
        z.append(raw, pos, n);
        pos += n;
    }
    unsigned a = 1, b = 0;
    for (size_t i = 0; i < raw.size(); i++) {
        a = (a + (unsigned char)raw[i]) % 65521;
        b = (b + a) % 65521;
    }
    put32be(z, (b << 16) | a);

    std::string out;
    out += (char)137; out += "PNG"; out += (char)13; out += (char)10; out += (char)26; out += (char)10;
    std::string ihdr;
    put32be(ihdr, fb.w); put32be(ihdr, fb.h);
    ihdr += (char)8; ihdr += (char)6; ihdr += (char)0; ihdr += (char)0; ihdr += (char)0;
    pngChunk(out, "IHDR", ihdr);
    pngChunk(out, "IDAT", z);
    pngChunk(out, "IEND", "");
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    fwrite(out.data(), 1, out.size(), f);
    fclose(f);
    return true;
}
