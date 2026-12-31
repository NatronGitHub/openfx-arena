// Writes the sample files of the hostDemo render test (tests/common/hostdemo.cmake) into the
// directory given as argument, with the libraries Arena links: ImageMagick (PNG, PSD for
// ReadPSD, BMP for ReadMisc), libzip (OpenRaster and Krita documents around the PNG), and
// a hand-written one-page PDF for ReadPDF, and an identity Hald CLUT (512x512) for
// HaldCLUT, which would otherwise download one, and a short stereo WAV file for AudioCurve
// (libsox reads WAV without an external codec). The sample_xy files are for tests/common/reader_window.cmake,
// the bad_ files for tests/common/reader_malformed.cmake (and bad_corrupt.psd and sample_half.psd for reader_window.cmake;
// the SVG samples of writeSelfReferences() for tests/regression/hostdemo/checks.cmake).
// sample_utf8.icc (lcms) is an sRGB profile whose description starts with a non-ASCII letter, for ReadPSD's
// ICC menus (tests/regression/hostdemo/checks.cmake).
#include <Magick++.h>
#include <lcms2.h>
#include <zip.h>

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

static const int kWidth = 64;
static const int kHeight = 48;

static std::string readFile(const std::string& path)
{
    std::ifstream f(path.c_str(), std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

// a zip file with the given entries (name, contents); the first entry is stored, the
// others deflated, as OpenRaster requires for "mimetype"
static bool writeZip(const std::string& path, const std::vector<std::pair<std::string, std::string> >& entries)
{
    std::remove(path.c_str());
    int err = 0;
    zip_t* z = zip_open(path.c_str(), ZIP_CREATE | ZIP_TRUNCATE, &err);
    if (!z) {
        return false;
    }
    for (size_t i = 0; i < entries.size(); ++i) {
        zip_source_t* src = zip_source_buffer(z, entries[i].second.data(), entries[i].second.size(), 0);
        if (!src) {
            zip_discard(z);
            return false;
        }
        zip_int64_t idx = zip_file_add(z, entries[i].first.c_str(), src, ZIP_FL_OVERWRITE);
        if (idx < 0) {
            zip_source_free(src);
            zip_discard(z);
            return false;
        }
        if (i == 0) {
            zip_set_file_compression(z, (zip_uint64_t)idx, ZIP_CM_STORE, 0);
        }
    }
    return zip_close(z) == 0;
}

// CRC-32 (ISO 3309), as in the zip format
static uint32_t crc32(const std::string& data)
{
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < data.size(); ++i) {
        c ^= static_cast<unsigned char>(data[i]);
        for (int k = 0; k < 8; ++k) {
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        }
    }
    return ~c;
}

// n bytes of v, little-endian
static void putLE(std::string* out, uint64_t v, int n)
{
    for (int i = 0; i < n; ++i) {
        *out += static_cast<char>((v >> (8 * i)) & 0xFF);
    }
}

// A zip file with the given stored entries, written by hand, since libzip writes only consistent
// archives: the entry hugeName says that its uncompressed size is hugeSize (with a zip64 extra
// field in the central directory if it doesn't fit in 32 bits), which a hostile file may say, but
// holds its real contents (tests/common/reader_malformed.cmake, #128).
static bool writeZipWithHugeEntry(const std::string& path, const std::vector<std::pair<std::string, std::string> >& entries,
                                  const std::string& hugeName, uint64_t hugeSize)
{
    std::string out, cd;
    for (size_t i = 0; i < entries.size(); ++i) {
        const std::string& name = entries[i].first;
        const std::string& data = entries[i].second;
        const uint64_t offset = out.size();
        const uint32_t crc = crc32(data);
        const uint64_t size = (name == hugeName) ? hugeSize : data.size();
        const bool zip64 = size >= 0xFFFFFFFFull;
        std::string extra;
        if (zip64) {
            putLE(&extra, 0x0001, 2); // zip64 extended information
            putLE(&extra, 8, 2);
            putLE(&extra, size, 8); // only the uncompressed size is 0xFFFFFFFF below
        }
        const int version = zip64 ? 45 : 20;
        // local file header
        putLE(&out, 0x04034b50, 4);
        putLE(&out, version, 2);
        putLE(&out, 0, 2); // flags
        putLE(&out, 0, 2); // stored
        putLE(&out, 0, 4); // time, date
        putLE(&out, crc, 4);
        putLE(&out, data.size(), 4);
        putLE(&out, zip64 ? 0xFFFFFFFFull : size, 4);
        putLE(&out, name.size(), 2);
        putLE(&out, extra.size(), 2);
        out += name + extra + data;
        // central directory header
        putLE(&cd, 0x02014b50, 4);
        putLE(&cd, version, 2);
        putLE(&cd, version, 2);
        putLE(&cd, 0, 2);
        putLE(&cd, 0, 2);
        putLE(&cd, 0, 4);
        putLE(&cd, crc, 4);
        putLE(&cd, data.size(), 4);
        putLE(&cd, zip64 ? 0xFFFFFFFFull : size, 4);
        putLE(&cd, name.size(), 2);
        putLE(&cd, extra.size(), 2);
        putLE(&cd, 0, 2); // comment
        putLE(&cd, 0, 2); // disk
        putLE(&cd, 0, 2); // internal attributes
        putLE(&cd, 0, 4); // external attributes
        putLE(&cd, offset, 4);
        cd += name + extra;
    }
    const uint64_t cdOffset = out.size();
    out += cd;
    // end of central directory
    putLE(&out, 0x06054b50, 4);
    putLE(&out, 0, 2);
    putLE(&out, 0, 2);
    putLE(&out, entries.size(), 2);
    putLE(&out, entries.size(), 2);
    putLE(&out, cd.size(), 4);
    putLE(&out, cdOffset, 4);
    putLE(&out, 0, 2);
    std::ofstream f(path.c_str(), std::ios::binary);
    f << out;
    return (bool)f;
}

// 4 bytes of v, big-endian, as in PNG
static void putBE(std::string* out, uint32_t v)
{
    for (int i = 3; i >= 0; --i) {
        *out += static_cast<char>((v >> (8 * i)) & 0xFF);
    }
}

static bool writeFile(const std::string& path, const std::string& contents)
{
    std::ofstream f(path.c_str(), std::ios::binary);
    f << contents;
    return (bool)f;
}

// a one-page PDF with the given content stream, with a correct cross-reference table; resources is
// the page's resource dictionary, and extra the objects after the content stream (5 0 R, ...)
static bool writePDF(const std::string& path, const std::string& stream, const std::string& resources = "<< >>",
                     const std::vector<std::string>& extra = std::vector<std::string>())
{
    std::vector<std::string> objects;
    objects.push_back("<< /Type /Catalog /Pages 2 0 R >>");
    objects.push_back("<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
    {
        std::ostringstream o;
        o << "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " << kWidth << " " << kHeight
          << "] /Contents 4 0 R /Resources " << resources << " >>";
        objects.push_back(o.str());
    }
    {
        std::ostringstream o;
        o << "<< /Length " << stream.size() << " >>\nstream\n" << stream << "\nendstream";
        objects.push_back(o.str());
    }
    objects.insert(objects.end(), extra.begin(), extra.end());
    std::ostringstream pdf;
    pdf << "%PDF-1.4\n";
    std::vector<size_t> offsets;
    for (size_t i = 0; i < objects.size(); ++i) {
        offsets.push_back((size_t)pdf.tellp());
        pdf << (i + 1) << " 0 obj\n" << objects[i] << "\nendobj\n";
    }
    const size_t xref = (size_t)pdf.tellp();
    pdf << "xref\n0 " << (objects.size() + 1) << "\n0000000000 65535 f \n";
    for (size_t i = 0; i < offsets.size(); ++i) {
        char line[32];
        std::snprintf(line, sizeof(line), "%010lu 00000 n \n", (unsigned long)offsets[i]);
        pdf << line;
    }
    pdf << "trailer\n<< /Size " << (objects.size() + 1) << " /Root 1 0 R >>\nstartxref\n" << xref << "\n%%EOF\n";
    std::ofstream f(path.c_str(), std::ios::binary);
    f << pdf.str();
    return (bool)f;
}

// An SVG document with body as its contents, and with one <image> per element of images, the
// attributes of each as given (the self-reference samples of ReadSVG, see writeSelfReferences())
static std::string svgImages(const std::vector<std::string>& images, const std::string& body = std::string())
{
    std::string svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"80\" height=\"80\">" + body;
    for (size_t i = 0; i < images.size(); ++i) {
        svg += "<image width=\"64\" height=\"48\" " + images[i] + "/>";
    }
    return svg + "</svg>\n";
}

// data in a gzip stream (RFC 1952) of one stored deflate block (RFC 1951), for data < 64 KiB
static std::string gzipStored(const std::string& data)
{
    std::string gz("\x1f\x8b\x08\0\0\0\0\0\0\xff\x01", 11);
    putLE(&gz, data.size(), 2);
    putLE(&gz, ~data.size() & 0xFFFF, 2);
    gz += data;
    putLE(&gz, crc32(data), 4);
    putLE(&gz, data.size(), 4);
    return gz;
}

// The samples of ReadSVG's guard against librsvg < 2.62.90, which loads files that refer back to
// a file being loaded until its stack overflows (#431; tests/regression/hostdemo/checks.cmake): an
// image of itself (bad_selfref.svg), two images of each other (bad_cycle_a/b.svg), a <use> of the
// image of bad_selfref.svg (bad_use_ext.svg), a fill with a pattern of another file whose image is
// the referring file (bad_fill_ext.svg, bad_fill_pat.svg), the same fill from an xml-stylesheet
// (bad_xss.svg, bad_xss.css), and a gzip-compressed SVG with an image of bad_selfref.svg
// (bad_gzip.svgz); and an image of a PNG file (sample_png.svg, of sample.png).
static bool writeSelfReferences(const std::string& dir)
{
    const std::string fill = "<rect width=\"80\" height=\"80\" fill=\"url(bad_fill_pat.svg#p)\"/>";
    return writeFile(dir + "/bad_selfref.svg", svgImages({"id=\"r\" xlink:href=\"bad_selfref.svg\""})) &&
        writeFile(dir + "/bad_cycle_a.svg", svgImages({"href=\"bad_cycle_b.svg\""})) &&
        writeFile(dir + "/bad_cycle_b.svg", svgImages({"href=\"bad_cycle_a.svg\""})) &&
        writeFile(dir + "/bad_use_ext.svg", svgImages({}, "<use href=\"bad_selfref.svg#r\"/>")) &&
        writeFile(dir + "/bad_fill_ext.svg", svgImages({}, fill)) &&
        writeFile(dir + "/bad_fill_pat.svg", svgImages({}, "<pattern id=\"p\" width=\"80\" height=\"80\" patternUnits=\"userSpaceOnUse\">"
                                                            "<image width=\"64\" height=\"48\" href=\"bad_fill_ext.svg\"/></pattern>")) &&
        writeFile(dir + "/bad_xss.svg", "<?xml-stylesheet type=\"text/css\" href=\"bad_xss.css\"?>\n" + svgImages({}, "<rect width=\"80\" height=\"80\"/>")) &&
        writeFile(dir + "/bad_xss.css", "rect { fill: url(bad_fill_pat.svg#p); }\n") &&
        writeFile(dir + "/bad_gzip.svgz", gzipStored(svgImages({"href=\"bad_selfref.svg\""}))) &&
        writeFile(dir + "/sample_png.svg", svgImages({"href=\"sample.png\""}));
}

int main(int argc, char** argv)
{
    if (argc != 2) {
        std::cerr << "Usage: " << argv[0] << " <output directory>" << std::endl;
        return 1;
    }
    const std::string dir = argv[1];
    Magick::InitializeMagick(argv[0]);
    try {
        Magick::Image image;
        image.size(Magick::Geometry(kWidth, kHeight));
        image.read("gradient:#204080-#e0c020");
        image.depth(8);
        image.write(dir + "/sample.png");
        image.write(dir + "/sample.psd");
        image.write(dir + "/sample.bmp");
        // another size, for the sequence case of tests/common/reader_window.cmake (#320)
        image.resize(Magick::Geometry(kWidth / 2, kHeight / 2));
        image.write(dir + "/sample_half.psd");
        Magick::Image hald;
        hald.read("hald:8");
        hald.depth(8);
        hald.write(dir + "/sample_hald.png");
    } catch (const std::exception& e) {
        std::cerr << "ImageMagick: " << e.what() << std::endl;
        return 1;
    }
    // an sRGB profile described "\u00C9cran sRGB", with lcms, as ReadPSD reads profiles
    {
        cmsHPROFILE profile = cmsCreate_sRGBProfile();
        cmsMLU* desc = cmsMLUalloc(nullptr, 1);
        const bool ok = profile && desc && cmsMLUsetWide(desc, "en", "US", L"\u00C9cran sRGB") &&
                        cmsWriteTag(profile, cmsSigProfileDescriptionTag, desc) &&
                        cmsSaveProfileToFile(profile, (dir + "/sample_utf8.icc").c_str());
        cmsMLUfree(desc);
        cmsCloseProfile(profile);
        if (!ok) {
            std::cerr << "lcms: can't write sample_utf8.icc" << std::endl;
            return 1;
        }
    }
    // the samples of the render window test (tests/common/reader_window.cmake): their pixels differ along x
    // and y, unlike the vertical gradient, so that a window copied at the wrong offset shows;
    // the alpha varies too, for the premultiplication in GenericReader
    try {
        std::vector<unsigned char> rgba((size_t)kWidth * kHeight * 4);
        for (int y = 0; y < kHeight; ++y) {
            for (int x = 0; x < kWidth; ++x) {
                unsigned char* p = &rgba[((size_t)y * kWidth + x) * 4];
                p[0] = (unsigned char)(x * 4);
                p[1] = (unsigned char)(y * 5);
                p[2] = (unsigned char)((x * 7 + y * 13) % 256);
                p[3] = (unsigned char)(128 + (x + 2 * y) % 128);
            }
        }
        Magick::Image xy;
        xy.read(kWidth, kHeight, "RGBA", Magick::CharPixel, &rgba[0]);
        xy.depth(8);
        xy.write("PNG32:" + dir + "/sample_xy.png");
        // ReadPSD and ReadMisc (ImageMagick writes a 32-bit BMP for an image with alpha)
        xy.write(dir + "/sample_xy.psd");
        xy.write(dir + "/sample_xy.bmp");
    } catch (const std::exception& e) {
        std::cerr << "ImageMagick: " << e.what() << std::endl;
        return 1;
    }
    const std::string png = readFile(dir + "/sample.png");
    const std::string pngXY = readFile(dir + "/sample_xy.png");
    if (png.empty() || pngXY.empty()) {
        std::cerr << "could not read " << dir << "/sample.png or sample_xy.png" << std::endl;
        return 1;
    }
    std::ostringstream size;
    size << "w=\"" << kWidth << "\" h=\"" << kHeight << "\"";
    std::vector<std::pair<std::string, std::string> > ora;
    ora.push_back(std::make_pair(std::string("mimetype"), std::string("image/openraster")));
    ora.push_back(std::make_pair(std::string("stack.xml"),
        "<?xml version='1.0' encoding='UTF-8'?>\n<image version=\"0.0.3\" " + size.str() +
        "><stack><layer name=\"background\" src=\"data/layer0.png\" x=\"0\" y=\"0\" opacity=\"1.0\"/></stack></image>\n"));
    std::vector<std::pair<std::string, std::string> > oraXY = ora;
    // the _big samples (tests/common/reader_window.cmake, #108): the XML gives a larger image (80x60) than the
    // PNG (sample_xy's 64x48); the PNG is anchored at the top-left corner of the image, and the
    // rest of the RoD is black. sample_offset.ora: an 80x60 canvas with one layer, sample_xy's
    // PNG, at x=10, y=5 from the top-left corner, and no merged image (so that the layer is
    // read), as GIMP and MyPaint save cropped layers. sample_noxy.ora: the same, but the layer
    // has neither x nor y, which are optional in stack.xml and default to 0 (#119)
    std::ostringstream bigSize;
    bigSize << "w=\"" << kWidth + 16 << "\" h=\"" << kHeight + 12 << "\"";
    std::vector<std::pair<std::string, std::string> > oraBig;
    oraBig.push_back(ora[0]);
    oraBig.push_back(std::make_pair(std::string("stack.xml"),
        "<?xml version='1.0' encoding='UTF-8'?>\n<image version=\"0.0.3\" " + bigSize.str() +
        "><stack><layer name=\"background\" src=\"data/layer0.png\" x=\"0\" y=\"0\" opacity=\"1.0\"/></stack></image>\n"));
    oraBig.push_back(std::make_pair(std::string("data/layer0.png"), pngXY));
    oraBig.push_back(std::make_pair(std::string("mergedimage.png"), pngXY));
    std::vector<std::pair<std::string, std::string> > oraOffset;
    oraOffset.push_back(ora[0]);
    oraOffset.push_back(std::make_pair(std::string("stack.xml"),
        "<?xml version='1.0' encoding='UTF-8'?>\n<image version=\"0.0.3\" " + bigSize.str() +
        "><stack><layer name=\"background\" src=\"data/layer0.png\" x=\"10\" y=\"5\" opacity=\"1.0\"/></stack></image>\n"));
    oraOffset.push_back(std::make_pair(std::string("data/layer0.png"), pngXY));
    std::vector<std::pair<std::string, std::string> > oraNoXY;
    oraNoXY.push_back(ora[0]);
    oraNoXY.push_back(std::make_pair(std::string("stack.xml"),
        "<?xml version='1.0' encoding='UTF-8'?>\n<image version=\"0.0.3\" " + bigSize.str() +
        "><stack><layer name=\"background\" src=\"data/layer0.png\" opacity=\"1.0\"/></stack></image>\n"));
    oraNoXY.push_back(std::make_pair(std::string("data/layer0.png"), pngXY));
    // sample_layers.ora: two layers, sample_xy's PNG on top of sample.png, and no merged image, which
    // OpenRaster requires since 0.0.2 (tests/regression/hostdemo/checks.cmake)
    std::vector<std::pair<std::string, std::string> > oraLayers;
    oraLayers.push_back(ora[0]);
    oraLayers.push_back(std::make_pair(std::string("stack.xml"),
        "<?xml version='1.0' encoding='UTF-8'?>\n<image version=\"0.0.3\" " + size.str() +
        "><stack><layer name=\"top\" src=\"data/layer1.png\" x=\"0\" y=\"0\" opacity=\"1.0\"/>"
        "<layer name=\"background\" src=\"data/layer0.png\" x=\"0\" y=\"0\" opacity=\"1.0\"/></stack></image>\n"));
    oraLayers.push_back(std::make_pair(std::string("data/layer1.png"), pngXY));
    oraLayers.push_back(std::make_pair(std::string("data/layer0.png"), png));
    ora.push_back(std::make_pair(std::string("data/layer0.png"), png));
    ora.push_back(std::make_pair(std::string("mergedimage.png"), png));
    oraXY.push_back(std::make_pair(std::string("data/layer0.png"), pngXY));
    oraXY.push_back(std::make_pair(std::string("mergedimage.png"), pngXY));
    std::ostringstream kritaSize;
    kritaSize << "width=\"" << kWidth << "\" height=\"" << kHeight << "\"";
    std::vector<std::pair<std::string, std::string> > kra;
    kra.push_back(std::make_pair(std::string("mimetype"), std::string("application/x-krita")));
    kra.push_back(std::make_pair(std::string("maindoc.xml"),
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<DOC><IMAGE name=\"sample\" " + kritaSize.str() +
        " colorspacename=\"RGBA\" mime=\"application/x-kra\"/></DOC>\n"));
    std::vector<std::pair<std::string, std::string> > kraXY = kra;
    kra.push_back(std::make_pair(std::string("mergedimage.png"), png));
    kraXY.push_back(std::make_pair(std::string("mergedimage.png"), pngXY));
    std::ostringstream kritaBigSize;
    kritaBigSize << "width=\"" << kWidth + 16 << "\" height=\"" << kHeight + 12 << "\"";
    std::vector<std::pair<std::string, std::string> > kraBig;
    kraBig.push_back(kra[0]);
    kraBig.push_back(std::make_pair(std::string("maindoc.xml"),
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<DOC><IMAGE name=\"sample\" " + kritaBigSize.str() +
        " colorspacename=\"RGBA\" mime=\"application/x-kra\"/></DOC>\n"));
    kraBig.push_back(std::make_pair(std::string("mergedimage.png"), pngXY));
    // a filled rectangle
    std::ostringstream content;
    content << "0.2 0.4 0.8 rg 0 0 " << kWidth << " " << kHeight << " re f "
            << "0.9 0.8 0.1 rg 16 12 32 24 re f";
    // 8 x 6 cells of 8 x 8 points, each of another colour (for tests/common/reader_window.cmake)
    std::ostringstream contentXY;
    for (int j = 0; j < 6; ++j) {
        for (int i = 0; i < 8; ++i) {
            contentXY << i / 7. << " " << j / 5. << " " << ((i + 2 * j) % 3) / 2. << " rg "
                      << i * 8 << " " << j * 8 << " 8 8 re f ";
        }
    }
    if (!writeZip(dir + "/sample.ora", ora) || !writeZip(dir + "/sample.kra", kra) || !writePDF(dir + "/sample.pdf", content.str()) ||
        !writeZip(dir + "/sample_xy.ora", oraXY) || !writeZip(dir + "/sample_xy.kra", kraXY) || !writePDF(dir + "/sample_xy.pdf", contentXY.str()) ||
        !writeZip(dir + "/sample_big.ora", oraBig) || !writeZip(dir + "/sample_big.kra", kraBig) ||
        !writeZip(dir + "/sample_offset.ora", oraOffset) || !writeZip(dir + "/sample_noxy.ora", oraNoXY) ||
        !writeZip(dir + "/sample_layers.ora", oraLayers)) {
        std::cerr << "could not write the samples in " << dir << std::endl;
        return 1;
    }
    // sample_cmap.pdf: text in a font that isn't embedded, whose encoding is the CMap ArenaTest-H of
    // the Adobe-Japan1 collection, which only the poppler data directory of
    // tests/regression/hostdemo/checks.cmake has (the ReadPDF case there)
    std::vector<std::string> cmapFont;
    cmapFont.push_back("<< /Type /Font /Subtype /Type0 /BaseFont /ArenaTest /Encoding /ArenaTest-H /DescendantFonts [6 0 R] >>");
    cmapFont.push_back("<< /Type /Font /Subtype /CIDFontType2 /BaseFont /ArenaTest"
                       " /CIDSystemInfo << /Registry (Adobe) /Ordering (Japan1) /Supplement 0 >> /FontDescriptor 7 0 R >>");
    cmapFont.push_back("<< /Type /FontDescriptor /FontName /ArenaTest /Flags 4 /FontBBox [0 0 1000 1000] /ItalicAngle 0"
                       " /Ascent 1000 /Descent 0 /CapHeight 1000 /StemV 80 >>");
    if (!writePDF(dir + "/sample_cmap.pdf", "BT /F1 24 Tf 8 12 Td <0001> Tj ET", "<< /Font << /F1 5 0 R >> >>", cmapFont)) {
        std::cerr << "could not write " << dir << "/sample_cmap.pdf" << std::endl;
        return 1;
    }
    // sample.png with a tEXt chunk whose CRC is wrong, right after the IHDR chunk (8 + 25 bytes), as a
    // .bmp file: ImageMagick picks the PNG coder from the contents, and libpng's "tEXt: CRC error" is
    // an ImageMagick warning, which Magick++ throws after reading the image, even from ping() (#280)
    {
        std::string text = "tEXt";
        text += std::string("Comment\0x", 9);
        std::string chunk;
        putBE(&chunk, static_cast<uint32_t>(text.size() - 4));
        chunk += text;
        putBE(&chunk, ~crc32(text));
        if (!writeFile(dir + "/sample_warning.bmp", png.substr(0, 33) + chunk + png.substr(33))) {
            std::cerr << "could not write " << dir << "/sample_warning.bmp" << std::endl;
            return 1;
        }
    }
    // sample.wav for AudioCurve (generator context, tests/functional/hostdemo/arena.txt and
    // tests/functional/nonascii/cases.cmake, #352): one second of stereo 16-bit PCM at 8 kHz, i.e.
    // 24 frames at AudioCurve's default 24 fps, a square wave whose amplitude grows over the
    // second, so that each frame gets a different peak
    {
        const uint32_t rate = 8000;
        const uint32_t frames = rate; // one second
        const uint16_t channels = 2;
        const uint16_t bytesPerSample = 2; // 16-bit
        const int halfPeriod = 20; // samples: 200 Hz at 8 kHz
        const int minPeak = 3000; // the peak goes from minPeak to minPeak + peakRange (< 32767)
        const int peakRange = 26000;
        std::string data;
        for (uint32_t i = 0; i < frames; ++i) {
            const int sign = (i / halfPeriod) % 2 ? -1 : 1;
            const int left = sign * static_cast<int>(minPeak + peakRange * i / frames);
            putLE(&data, static_cast<uint16_t>(left), bytesPerSample);
            putLE(&data, static_cast<uint16_t>(left / 2), bytesPerSample);
        }
        const uint32_t fmtSize = 16; // the PCM fmt chunk
        std::string wav = "RIFF";
        // the RIFF size: "WAVE", the fmt chunk (8-byte header + fmtSize), the data chunk (8-byte
        // header + data)
        putLE(&wav, 4 + (8 + fmtSize) + (8 + data.size()), 4);
        wav += "WAVEfmt ";
        putLE(&wav, fmtSize, 4);
        putLE(&wav, 1, 2); // PCM
        putLE(&wav, channels, 2);
        putLE(&wav, rate, 4);
        putLE(&wav, rate * channels * bytesPerSample, 4); // bytes per second
        putLE(&wav, channels * bytesPerSample, 2); // bytes per sample frame
        putLE(&wav, 8 * bytesPerSample, 2); // bits per sample
        wav += "data";
        putLE(&wav, data.size(), 4);
        if (!writeFile(dir + "/sample.wav", wav + data)) {
            std::cerr << "could not write " << dir << "/sample.wav" << std::endl;
            return 1;
        }
    }
    // malformed files, which the readers must reject cleanly: see tests/common/reader_malformed.cmake
    std::vector<std::pair<std::string, std::string> > kraNoSize;
    kraNoSize.push_back(kra[0]);
    kraNoSize.push_back(std::make_pair(std::string("maindoc.xml"),
        std::string("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<DOC><IMAGE name=\"sample\" colorspacename=\"RGBA\"/></DOC>\n")));
    kraNoSize.push_back(kra[2]);
    std::vector<std::pair<std::string, std::string> > oraNoSize;
    oraNoSize.push_back(ora[0]);
    oraNoSize.push_back(std::make_pair(std::string("stack.xml"),
        std::string("<?xml version='1.0' encoding='UTF-8'?>\n<image version=\"0.0.3\"><stack><layer name=\"background\" src=\"data/layer0.png\"/></stack></image>\n")));
    oraNoSize.push_back(ora[2]);
    oraNoSize.push_back(ora[3]);
    std::vector<std::pair<std::string, std::string> > oraHugeCanvas = oraNoSize;
    oraHugeCanvas[1].second = "<?xml version='1.0' encoding='UTF-8'?>\n<image version=\"0.0.3\" w=\"200000000\" h=\"200000000\"><stack><layer name=\"background\" src=\"data/layer0.png\"/></stack></image>\n";
    // a PNG with only an IHDR (65535x65535, 8-bit RGBA) and an IEND chunk
    std::string bomb = "\x89PNG\r\n\x1a\n";
    {
        std::string ihdr = "IHDR";
        const unsigned char header[13] = { 0, 0, 0xFF, 0xFF, 0, 0, 0xFF, 0xFF, 8, 6, 0, 0, 0 };
        ihdr.append(reinterpret_cast<const char*>(header), sizeof(header));
        std::string chunk;
        putBE(&chunk, 13);
        chunk += ihdr;
        putBE(&chunk, crc32(ihdr));
        bomb += chunk;
        bomb += std::string("\0\0\0\0IEND", 8);
        putBE(&bomb, crc32("IEND"));
    }
    // the merged image of sample.kra cut 4 bytes into its IDAT data: a valid header under the cap, then
    // an image that lodepng can't decode
    const std::string& kraPNG = kra[2].second;
    const std::string::size_type idat = kraPNG.find("IDAT");
    if (idat == std::string::npos) {
        std::cerr << "sample.kra's merged image has no IDAT chunk" << std::endl;
        return 1;
    }
    std::vector<std::pair<std::string, std::string> > kraTrunc(kra);
    kraTrunc[2].second = kraPNG.substr(0, idat + 8);
    std::vector<std::pair<std::string, std::string> > kraBomb;
    kraBomb.push_back(kra[0]);
    kraBomb.push_back(kra[1]);
    kraBomb.push_back(std::make_pair(std::string("mergedimage.png"), bomb));
    const std::string corrupt = "PK\x03\x04 this is not a zip file";
    if (!writeZip(dir + "/bad_nosize.kra", kraNoSize) || !writeZip(dir + "/bad_nosize.ora", oraNoSize) ||
        !writeZip(dir + "/bad_hugecanvas.ora", oraHugeCanvas) ||
        !writeZipWithHugeEntry(dir + "/bad_hugexml.kra", kra, "maindoc.xml", 0x7FFFFFFFFFFFFFFFull) ||
        !writeZipWithHugeEntry(dir + "/bad_hugexml.ora", ora, "stack.xml", 0xFFFFFFFFFFFFFFFFull) ||
        !writeZipWithHugeEntry(dir + "/bad_hugepng.kra", kra, "mergedimage.png", 0x7FFFFFFFFFFFFFFFull) ||
        !writeZipWithHugeEntry(dir + "/bad_hugepng.ora", ora, "mergedimage.png", 0xFFFFFFFFFFFFFFFFull) ||
        !writeFile(dir + "/bad_corrupt.kra", corrupt) || !writeFile(dir + "/bad_corrupt.ora", corrupt) ||
        !writeFile(dir + "/bad_corrupt.cdr", corrupt) ||
        !writeFile(dir + "/bad_corrupt.bmp", "BM this is not a BMP file") ||
        !writeFile(dir + "/bad_corrupt.psd", "8BPS this is not a PSD file") ||
        !writeFile(dir + "/bad_corrupt.svg", "this is not an SVG file\n") ||
        !writeFile(dir + "/bad_empty.svg", "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"0\" height=\"0\"></svg>\n") ||
        !writeFile(dir + "/bad_huge.svg", "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"1e12\" height=\"1e12\"></svg>\n") ||
        !writeSelfReferences(dir) ||
        !writeZip(dir + "/bad_pngbomb.kra", kraBomb) || !writeZip(dir + "/bad_truncpng.kra", kraTrunc)) {
        std::cerr << "could not write the malformed samples in " << dir << std::endl;
        return 1;
    }
    return 0;
}
