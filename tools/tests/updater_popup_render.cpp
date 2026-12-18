// burnout-nx (the in-game updater): draws the update popup (app/src/updater/updater_popup.cpp) on a PC, without the
// game, into PPM pictures: one per state (the offer, the preview's offer, downloading, failed, the preview's note) at
// 1280x720 (handheld) and 1920x1080 (docked). A small software rasteriser fills ImGui's triangles (vertex colours, the
// font atlas, clip rectangles); a grey gradient stands in for the game's picture. The console's font is not on a PC:
// pass a TTF (a bold sans) for the face, else ImGui's own.
//
// Build (from the repository root):
//   clang++ -std=c++20 -O2 -Iapp/thirdparty/imgui -Iapp/src/updater tools/tests/updater_popup_render.cpp
//     app/src/updater/updater_popup.cpp app/thirdparty/imgui/imgui.cpp app/thirdparty/imgui/imgui_draw.cpp
//     app/thirdparty/imgui/imgui_tables.cpp app/thirdparty/imgui/imgui_widgets.cpp -o updater_popup_render
//   ./updater_popup_render <out-dir> [font.ttf]
#include "updater_popup.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace burnout::updater;

namespace {

struct Image {
  int w, h;
  std::vector<float> rgb;  // 0..1
};

const unsigned char* g_tex = nullptr;
int g_tw = 0, g_th = 0;

void Raster(Image& img, const ImDrawList* dl) {
  const ImDrawVert* vb = dl->VtxBuffer.Data;
  const ImDrawIdx* ib = dl->IdxBuffer.Data;
  for (const ImDrawCmd& cmd : dl->CmdBuffer) {
    if (cmd.UserCallback) continue;
    const int cx0 = std::max(0, int(cmd.ClipRect.x)), cy0 = std::max(0, int(cmd.ClipRect.y));
    const int cx1 = std::min(img.w, int(std::ceil(cmd.ClipRect.z))), cy1 = std::min(img.h, int(std::ceil(cmd.ClipRect.w)));
    for (unsigned e = 0; e < cmd.ElemCount; e += 3) {
      const ImDrawVert& a = vb[cmd.VtxOffset + ib[cmd.IdxOffset + e]];
      const ImDrawVert& b = vb[cmd.VtxOffset + ib[cmd.IdxOffset + e + 1]];
      const ImDrawVert& c = vb[cmd.VtxOffset + ib[cmd.IdxOffset + e + 2]];
      const float area = (b.pos.x - a.pos.x) * (c.pos.y - a.pos.y) - (b.pos.y - a.pos.y) * (c.pos.x - a.pos.x);
      if (std::fabs(area) < 1e-6f) continue;
      const int x0 = std::max(cx0, int(std::floor(std::min({a.pos.x, b.pos.x, c.pos.x}))));
      const int x1 = std::min(cx1, int(std::ceil(std::max({a.pos.x, b.pos.x, c.pos.x}))));
      const int y0 = std::max(cy0, int(std::floor(std::min({a.pos.y, b.pos.y, c.pos.y}))));
      const int y1 = std::min(cy1, int(std::ceil(std::max({a.pos.y, b.pos.y, c.pos.y}))));
      for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
          const float px = x + 0.5f, py = y + 0.5f;
          const float w0 = ((b.pos.x - px) * (c.pos.y - py) - (b.pos.y - py) * (c.pos.x - px)) / area;
          const float w1 = ((c.pos.x - px) * (a.pos.y - py) - (c.pos.y - py) * (a.pos.x - px)) / area;
          const float w2 = 1.0f - w0 - w1;
          if (w0 < 0 || w1 < 0 || w2 < 0) continue;
          float col[4];
          for (int k = 0; k < 4; ++k) {
            const float ca = float((a.col >> (8 * k)) & 0xFF) / 255.0f, cb = float((b.col >> (8 * k)) & 0xFF) / 255.0f,
                        cc = float((c.col >> (8 * k)) & 0xFF) / 255.0f;
            col[k] = ca * w0 + cb * w1 + cc * w2;
          }
          const float u = a.uv.x * w0 + b.uv.x * w1 + c.uv.x * w2, v = a.uv.y * w0 + b.uv.y * w1 + c.uv.y * w2;
          const int tx = std::clamp(int(u * g_tw), 0, g_tw - 1), ty = std::clamp(int(v * g_th), 0, g_th - 1);
          const unsigned char* t = g_tex + 4 * (ty * g_tw + tx);
          for (int k = 0; k < 4; ++k) col[k] *= float(t[k]) / 255.0f;
          float* d = &img.rgb[3 * (y * img.w + x)];
          for (int k = 0; k < 3; ++k) d[k] = d[k] * (1.0f - col[3]) + col[k] * col[3];
        }
    }
  }
}

void Background(Image& img) {
  for (int y = 0; y < img.h; ++y)
    for (int x = 0; x < img.w; ++x) {  // a dusk road: dark blue sky, a lighter horizon, grey asphalt with lanes
      float* d = &img.rgb[3 * (y * img.w + x)];
      const float fy = float(y) / img.h, fx = float(x) / img.w;
      if (fy < 0.55f) {
        d[0] = 0.10f + 0.35f * fy, d[1] = 0.12f + 0.25f * fy, d[2] = 0.22f + 0.2f * fy;
      } else {
        const float lane = std::fabs(fx - 0.5f) * 2.0f;
        const bool stripe = std::fabs(lane - (fy - 0.55f) * 1.3f) < 0.01f;
        d[0] = d[1] = d[2] = stripe ? 0.8f : 0.18f + 0.1f * (1.0f - fy);
      }
    }
}

bool WritePpm(const Image& img, const std::string& path) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  std::fprintf(f, "P6\n%d %d\n255\n", img.w, img.h);
  for (float v : img.rgb) std::fputc(int(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f), f);
  std::fclose(f);
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <out-dir> [font.ttf]\n", argv[0]);
    return 2;
  }
  const std::string out = argv[1];
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;  // no imgui.ini left behind
  ImFont* font = argc > 2 ? io.Fonts->AddFontFromFileTTF(argv[2], 64.0f) : nullptr;
  if (!font) font = io.Fonts->AddFontDefault();
  io.Fonts->Build();
  unsigned char* pixels = nullptr;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &g_tw, &g_th);
  g_tex = pixels;
  io.Fonts->SetTexID(ImTextureID(1));

  OfferInfo offer{"0.5.11", "0.5.12", "v0.5.12", false};
  OfferInfo preview{"0.5.11", "0.5.12", "v0.5.12", true};
  struct Case {
    const char* name;
    PopupView view;
  };
  std::vector<Case> cases = {
      {"offer", {Phase::kOffer, offer, 0.0f, "", 1.0f}},
      {"preview", {Phase::kOffer, preview, 0.0f, "", 1.0f}},
      {"downloading", {Phase::kDownloading, offer, 0.42f, "", 1.0f}},
      {"failed", {Phase::kFailed, offer, 0.0f, "the download's SHA-256 does not match the release's", 1.0f}},
      {"preview_done",
       {Phase::kPreviewDone, preview, 0.0f, "PREVIEW: A would download, check and install it, then restart", 1.0f}},
  };
  int written = 0;
  for (auto [w, h] : {std::pair{1280, 720}, std::pair{1920, 1080}}) {
    for (const Case& c : cases) {
      io.DisplaySize = ImVec2(float(w), float(h));
      io.DeltaTime = 1.0f / 60.0f;
      ImGui::NewFrame();
      DrawPopup(ImGui::GetForegroundDrawList(), font, float(w), float(h), c.view);
      ImGui::Render();
      Image img{w, h, std::vector<float>(size_t(w) * h * 3)};
      Background(img);
      const ImDrawData* dd = ImGui::GetDrawData();
      for (int k = 0; k < dd->CmdListsCount; ++k) Raster(img, dd->CmdLists[k]);
      const std::string path = out + "/updater_" + c.name + "_" + std::to_string(h) + "p.ppm";
      if (WritePpm(img, path)) ++written;
    }
  }
  ImGui::DestroyContext();
  std::printf("updater_popup_render: %d pictures in %s\n", written, out.c_str());
  return written == 10 ? 0 : 1;
}
