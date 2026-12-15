#include "svg_recorder.h"

#include <cmath>
#include <cstdio>

namespace fv {
namespace {

void add_number(std::string& out, float v) {
    char buffer[32];
    double r = std::round(static_cast<double>(v) * 100.0) / 100.0;
    if (r == 0.0) r = 0.0; // no "-0"
    std::snprintf(buffer, sizeof buffer, "%.2f", r);
    out += buffer;
}

} // namespace

std::string record_svg(const fv_frame& frame, const fv_style_info& info) {
    std::string out = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 ";
    add_number(out, frame.width);
    out += ' ';
    add_number(out, frame.height);
    out += "\" data-style=\"";
    out += info.id;
    out += "\">\n";
    for (uint32_t i = 0; i < frame.count; ++i) {
        const fv_instance& n = frame.items[i];
        out += "  <use href=\"#";
        out += n.sprite < info.sprite_count ? info.sprites[n.sprite].resource : "UNKNOWN";
        out += "\" transform=\"matrix(";
        const float m[6] = {n.m.a, n.m.b, n.m.c, n.m.d, n.m.e, n.m.f};
        for (int k = 0; k < 6; ++k) {
            if (k) out += ',';
            add_number(out, m[k]);
        }
        out += ")\" tint=\"";
        for (int k = 0; k < 4; ++k) {
            if (k) out += ',';
            add_number(out, n.tint[k]);
        }
        out += '"';
        if (n.flags & FV_ADDITIVE) out += " additive=\"1\"";
        if (n.flags & (FV_BEND | FV_CURVE)) {
            const bool curve = (n.flags & FV_CURVE) != 0;
            out += curve ? " curve=\"" : ((n.flags & FV_BEND_ALONG_X) ? " bend-x=\"" : " bend=\"");
            for (int k = 0; k < (curve ? 8 : 4); ++k) {
                if (k) out += ',';
                add_number(out, n.shape[k]);
            }
            out += '"';
        }
        out += "/>\n";
    }
    out += "</svg>\n";
    return out;
}

} // namespace fv
