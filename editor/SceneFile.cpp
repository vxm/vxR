#include "SceneFile.h"
#include "Document.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace studio {
namespace {
using View = std::string_view;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
static_assert(std::numeric_limits<unsigned char>::digits == 8 &&
              sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);

constexpr View magic = "VXRB\r\n\x1a\n";
constexpr U32 version = 1;
constexpr U32 chunkCount = 2;

U32 crc32(View bytes) {
    static constexpr auto table = [] {
        std::array<U32,256> t{};
        for (U32 i=0; i<t.size(); ++i) {
            U32 x=i;
            for (int bit=0; bit<8; ++bit) x=(x>>1)^((x&1) ? 0xedb88320u : 0u);
            t[i]=x;
        }
        return t;
    }();
    U32 crc=0xffffffffu;
    for (unsigned char b:bytes) crc=(crc>>8)^table[(crc^b)&255];
    return ~crc;
}

void put(std::string &out, U64 value, unsigned width=8) {
    for (unsigned i=0; i<width; ++i, value>>=8) out.push_back(char(value&255));
}

View take(View &in, U64 length) {
    if (length>in.size()) throw std::invalid_argument("Truncated Studio binary scene.");
    const auto part=in.substr(0,length);
    in.remove_prefix(length);
    return part;
}

U64 get(View &in, unsigned width) {
    const auto part=take(in,width);
    U64 value=0;
    for (unsigned i=0; i<width; ++i) value|=U64(static_cast<unsigned char>(part[i]))<<(8*i);
    return value;
}

void chunk(std::string &out, View tag, View data) {
    out.append(tag);
    put(out,crc32(data),4);
    put(out,data.size());
    out.append(data);
}

View readChunk(View &in, View tag) {
    if (take(in,4)!=tag) throw std::invalid_argument("Unexpected Studio binary scene chunk.");
    const auto checksum=get(in,4);
    const auto size=get(in,8);
    const auto data=take(in,size);
    if (crc32(data)!=checksum) throw std::invalid_argument("Damaged Studio binary scene checksum.");
    return data;
}

// Document::parse has already checked the grammar and component counts.
// Keep strings in TEXT. Numeric records also carry the actual binary64 values.
void values(std::string &out, const std::string &raw) {
    const auto tag=out.size();
    out.push_back(0);
    if (raw.front()=='"') return;
    const bool matrix=raw.front()=='[';
    const char *p=raw.c_str()+matrix, *end=raw.c_str()+raw.size()-matrix;
    while (p<end) {
        if (*p==' ' || *p=='\t') { ++p; continue; }
        char *next;
        const double x=std::strtod(p,&next);
        if (next==p || next>end || !std::isfinite(x))
            throw std::invalid_argument("Invalid binary scene number.");
        U64 bits;
        std::memcpy(&bits,&x,sizeof(bits));
        put(out,bits);
        p=next;
    }
    out[tag]=char((out.size()-tag-1)/8);
}

std::string sceneIndex(const Document &doc) {
    std::string out;
    put(out,doc.nodes().size());
    out.resize(8+8*doc.nodes().size());
    for (std::size_t i=0; i<doc.nodes().size(); ++i) {
        // Each node can be addressed directly by ordinal within INDX.
        const auto offset=U64(out.size());
        for (unsigned b=0; b<8; ++b) out[8+8*i+b]=char((offset>>(8*b))&255);
        const auto &node=doc.nodes()[i];
        put(out,node.fields.size());
        for (const auto &f:node.fields) {
            put(out,f.key.size());
            out+=f.key;
            put(out,doc.valueOffset(i,f));
            put(out,f.value.size());
            values(out,f.value);
        }
    }
    return out;
}
} // namespace

bool isBinaryScene(const std::filesystem::path &path) {
    const auto ext=path.extension().string();
    return ext.size()==4 && (ext[1]=='v' || ext[1]=='V') &&
           (ext[2]=='x' || ext[2]=='X') && (ext[3]=='b' || ext[3]=='B');
}

std::string encodeSceneFile(const std::filesystem::path &path, const std::string &sceneText) {
    if (!isBinaryScene(path)) return sceneText;
    const auto index=sceneIndex(Document::parse(sceneText));
    std::string out(magic);
    put(out,version,4);
    put(out,chunkCount,4);
    chunk(out,"TEXT",sceneText);
    chunk(out,"INDX",index);
    return out;
}

Document decodeSceneFile(const std::filesystem::path &path, const std::string &bytes) {
    View in(bytes);
    if (!isBinaryScene(path)) {
        if (in.substr(0,magic.size())==magic)
            throw std::invalid_argument("Open a Studio binary scene with the .vxb extension.");
        return Document::parse(bytes);
    }
    if (take(in,magic.size())!=magic) throw std::invalid_argument("Expected a Studio binary scene.");
    if (get(in,4)!=version) throw std::invalid_argument("Unsupported Studio binary scene version.");
    if (get(in,4)!=chunkCount) throw std::invalid_argument("Unexpected Studio binary scene chunk count.");
    const auto source=readChunk(in,"TEXT");
    const auto index=readChunk(in,"INDX");
    if (!in.empty()) throw std::invalid_argument("Unexpected data after the Studio binary scene.");
    // Never seek or allocate from file-supplied node counts, lengths or offsets.
    // Check even a correctly checksummed index against the editable source.
    auto document=Document::parse(std::string(source));
    if (index!=sceneIndex(document))
        throw std::invalid_argument("The Studio binary index does not match its scene.");
    return document;
}

} // namespace studio
