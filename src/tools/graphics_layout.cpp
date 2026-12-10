#include "graphics_menu.h"
#include <algorithm>
#include <optional>

namespace {
struct Labels {
    const char *title, *resolution, *aa, *rate, *display, *original, *off, *unlocked;
    const char *open, *apply, *back, *applied, *applying, *unsupported, *save_failed;
    const char *aspect, *vsync, *fps, *on, *anisotropy;
    const char *scale, *preset, *filter, *area, *linear, *internal, *output, *frame_times;
};

struct DifficultyLabels {
    const char* title;
    const char* modes[3];
    const char* description[3][2];
    const char* start;
};
constexpr DifficultyLabels difficulty_labels[] = {
    {"Choose difficulty", {"Original", "Hard", "Nightmare"},
     {{"Original enemy damage and Speed.", "Standard Weapon Energy gain."},
      {"Enemy attacks deal 18% more damage.", "Enemies act sooner. You gain less Weapon Energy."},
      {"Enemy attacks deal 35% more damage.", "Enemies get even faster at half health."}}, "Start game"},
    {"Choisir la difficulté", {"Originale", "Difficile", "Cauchemar"},
     {{"Dégâts et vitesse des ennemis d’origine.", "Gain d’énergie d’arme normal."},
      {"Les ennemis infligent 18 % de dégâts en plus.", "Ils agissent plus vite. Le gain d’énergie d’arme diminue."},
      {"Les ennemis infligent 35 % de dégâts en plus.", "À mi-vie, ils accélèrent encore."}}, "Commencer"},
    {"Schwierigkeit wählen", {"Original", "Schwer", "Albtraum"},
     {{"Gegner haben ihre ursprünglichen Kampfwerte.", "Du erhältst die normale Waffenenergie."},
      {"Gegner verursachen 18 % mehr Schaden.", "Sie handeln früher. Du erhältst weniger Waffenenergie."},
      {"Gegner verursachen 35 % mehr Schaden.", "Ab halber Lebensenergie werden sie noch schneller."}}, "Spiel starten"}
};
const Labels strings[] = {
    {"Graphics", "Render resolution", "Anti-aliasing", "Frame rate", "Match display", "Original", "Off", "Unlocked",
     "Open graphics settings", "Apply", "Back", "Settings saved", "Applying…", "Mode unavailable", "Applied for this session",
     "Aspect ratio", "VSync", "Show FPS", "On", "Anisotropic filtering",
     "Render scale", "Resolution preset", "Downsampling", "Area average", "Bilinear", "Internal", "Output", "Frame-time graph"},
    {"Graphismes", "Résolution de rendu", "Anticrénelage", "Images par seconde", "Selon l’écran", "D’origine", "Désactivé", "Illimité",
     "Ouvrir les réglages graphiques", "Appliquer", "Retour", "Réglages enregistrés", "Application…", "Mode indisponible", "Appliqué pour cette session",
     "Format d’image", "Synchro verticale", "Compteur d’IPS", "Activé", "Filtrage anisotrope",
     "Échelle de rendu", "Résolution choisie", "Réduction", "Moyenne", "Bilinéaire", "Interne", "Sortie", "Durée des images"},
    {"Grafik", "Renderauflösung", "Kantenglättung", "Bildrate", "Wie Bildschirm", "Original", "Aus", "Unbegrenzt",
     "Grafikeinstellungen öffnen", "Anwenden", "Zurück", "Einstellungen gespeichert", "Wird angewendet…", "Modus nicht verfügbar", "Für diese Sitzung übernommen",
     "Bildformat", "VSync", "FPS-Anzeige", "Ein", "Anisotrope Filterung",
     "Renderskalierung", "Auflösungsvorgabe", "Verkleinerung", "Flächenmittel", "Bilinear", "Intern", "Ausgabe", "Framezeit-Diagramm"}
};
}

void draw_graphics_menu(const GraphicsMenu& menu, GraphicsCanvas& canvas) {
    auto row = [&](int y, bool selected) {
        canvas.fill(18, y, 443, 26, selected ? 0xa4ef83 : 0x4aab50);
        canvas.fill(20, y + 2, 439, 22, selected ? 0x344e40 : 0x192c30);
        if (selected) canvas.fill(20, y + 2, 4, 22, 0xcbff98);
    };
    const auto& t = strings[menu.language];
    if (menu.page == GraphicsPage::NewGameDifficulty) {
        const auto& d = difficulty_labels[menu.language];
        canvas.fill(0, 0, 480, 360, 0x121c32);
        canvas.fill(0, 0, 480, 46, 0x202c40);
        canvas.label(d.title, 21, 9, 438, 21);
        for (int i = 0; i < 3; ++i) {
            const int y = 72 + 42 * i;
            row(y, i == menu.row);
            canvas.label(d.modes[i], 34, y + 1, 411, 16);
        }
        canvas.label(d.description[menu.row][0], 25, 216, 430, 16);
        canvas.label(d.description[menu.row][1], 25, 241, 430, 16);
        const auto& prompts = controls::prompt_labels();
        canvas.label(prompts[controls::A] + "  " + d.start + "     " + prompts[controls::B] + "  " + t.back,
                     20, 324, 438, 15, true);
    } else if (menu.page == GraphicsPage::Graphics) {
        canvas.fill(0, 0, 480, 360, 0x121c32);
        canvas.fill(0, 0, 480, 42, 0x202c40);
        canvas.label(t.title, 21, 7, 438, 20);
        static constexpr const char* hdr_names[][3] = {{"HDR output","Paper white","Peak brightness"},{"Sortie HDR","Blanc de référence","Luminosité maximale"},{"HDR-Ausgabe","Referenzweiß","Spitzenhelligkeit"}};
        const auto& hdr=hdr_names[menu.language];
        // The game enters its 50 Hz or 60 Hz mode once, as it starts.
        static constexpr const char* mode_names[][2] = {
            {"Video mode", "The video mode changes when the game next starts"},
            {"Mode vidéo", "Le mode vidéo changera au prochain lancement du jeu"},
            {"Videomodus", "Der Videomodus wechselt beim nächsten Spielstart"}};
        const auto& mode = mode_names[menu.language];
        const char* names[] = {t.resolution, t.aa, t.rate, mode[0], t.aspect, t.vsync, t.fps, t.anisotropy, t.scale, t.filter, t.frame_times,hdr[0],hdr[1],hdr[2]};
        const auto s = menu.draft;
        std::string values[] = {
            s.supersampling ? t.scale : s.height == 0 ? t.display : s.height == 480 ? t.original :
                s.height == 2160 ? "2160p (4K)" : std::to_string(s.height) + "p",
            s.samples ? std::to_string(s.samples) + "× MSAA" : t.off,
            s.rate == 0 ? t.original : s.rate == -1 ? t.display : s.rate == -2 ? t.unlocked :
                std::to_string(s.rate) + " fps",
            s.sixty_hz ? "60 Hz" : "50 Hz",
            s.widescreen ? "16:9" : "4:3", s.vsync ? t.on : t.off, s.show_fps ? t.on : t.off,
            s.anisotropy > 1 ? std::to_string(s.anisotropy) + "×" : t.off,
            s.supersampling ? std::to_string(s.supersampling) + "%" : t.preset,
            s.linear_downsample ? t.linear : t.area, s.show_frame_times ? t.on : t.off,
            s.hdr ? (video_hdr_active() ? "Auto (HDR)" : "Auto (SDR)") : t.off,
            std::to_string(s.paper_white)+" cd/m²", s.peak_nits ? std::to_string(s.peak_nits)+" cd/m²" : t.display
        };
        constexpr int visible = 7;
        const int first = std::min(std::max(0, menu.row - visible + 1), graphics_menu_rows - visible);
        for (int i = first; i < first + visible; ++i) {
            const int y = 47 + 31 * (i - first);
            row(y, i == menu.row);
            canvas.label(names[i], 32, y + 1, 222, 16);
            canvas.label(i == menu.row ? "‹   " + values[i] + "   ›" : values[i],
                  250, y + 1, 190, 16, true);
        }
        const char* result = nullptr;
        switch (menu.result) {
        case GraphicsResult::Applying: result = t.applying; break;
        case GraphicsResult::Applied: result = t.applied; break;
        case GraphicsResult::Unsupported: result = t.unsupported; break;
        case GraphicsResult::LowerSamples: {
            static constexpr const char* messages[] = {"Applied with lower MSAA", "Appliqué avec un MSAA réduit", "Mit niedrigerem MSAA übernommen"};
            result = messages[menu.language];
            break;
        }
        case GraphicsResult::SaveFailed: result = t.save_failed; break;
        case GraphicsResult::Ready: break;
        }
        if (s.sixty_hz != menu.sixty_hz_now && (menu.result == GraphicsResult::Ready || menu.result == GraphicsResult::Applied))
            result = mode[1];
        const auto dims = video_picture_size(s);
        auto size = [](int w, int h) { return std::to_string(w) + "×" + std::to_string(h); };
        canvas.label(std::string(t.internal) + " " + size(dims.internal_w, dims.internal_h) + "     " +
                     t.output + " " + size(dims.output_w, dims.output_h), 24, 269, 436, 14);
        if (result) canvas.label(result, 25, 295, 415, 14);
        const auto& prompts = controls::prompt_labels();
        canvas.label(prompts[controls::A] + "  " + t.apply + "     " +
                     prompts[controls::B] + "  " + t.back, 20, 324, 438, 15, true);
    } else {
        bool selected = menu.page == GraphicsPage::Selected;
        row(257, selected);
        canvas.label(std::string(t.title) + "…", 37, 258, 390, 16);
        canvas.label("›", 410, 256, 32, 19, true);
        if (selected) {
            canvas.fill(0, 0, 480, 40, 0x22252b);
            canvas.label(t.open, 18, 10, 442, 16);
        }
    }
}

bool paint_graphics_menu(int width, int height, std::vector<uint8_t>& pixels) {
    static std::optional<GraphicsMenu> previous;
    static int last_width = 0, last_height = 0;
    const auto menu = graphics_menu_snapshot();
    if (menu.page == GraphicsPage::Graphics) video_preview_samples(menu.draft);
    static uint64_t revision = 0;
    static PictureSize last_size{};
    static bool was_hdr = false;
    const bool hdr = video_hdr_active();
    const auto size = menu.page == GraphicsPage::Graphics ? video_picture_size(menu.draft) : PictureSize{};
    if (previous == menu && last_width == width && last_height == height && revision == controls::prompt_revision() &&
        size == last_size && was_hdr == hdr) return false;
    was_hdr = hdr;
    last_size = size;
    revision = controls::prompt_revision();
    pixels.clear();
    if (menu.page != GraphicsPage::Hidden && !rasterize_graphics_menu(menu, width, height, pixels)) {
        previous.reset();
        pixels.clear();
        return true;
    }
    previous = menu;
    last_width = width;
    last_height = height;
    return true;
}
