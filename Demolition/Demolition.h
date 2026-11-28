// Demolition.h - captures every window, then demolishes them one at a time
// like buildings in a controlled implosion: charges blink, the base blows,
// the window drops into its own footprint, debris scatters and dust rolls out.
#pragma once

#include "../Common/Overlay.h"
#include "../Common/WindowEnum.h"
#include "../Common/Capture.h"
#include "../Common/D2DHelpers.h"
#include "../Common/Audio.h"

#include <functional>

namespace demo
{
    // A window's pixels captured before the overlay appears.
    struct CapturedWindow
    {
        dd::TopWindow info;
        RECT rect{};              // Screen rectangle the image covers.
        dd::CapturedImage image;
        bool fromScreen = false;  // True if PrintWindow failed and we used the screen grab.
    };

    // Everything grabbed from the live desktop (CPU side only).
    struct DesktopSnapshot
    {
        RECT virtualScreen{};
        dd::CapturedImage screen;
        std::vector<CapturedWindow> windows; // Front-to-back.
        std::vector<RECT> taskbars;          // Screen coordinates.
    };

    struct ShowOptions
    {
        // true:  rubble falls all the way to the bottom of the screen (the top
        //        of the taskbar) and settles into a low heap there (default).
        // false: rubble piles up at the foot of each window.
        bool rubbleToFloor = true;

        // true: nothing happens on its own. The caller plants charges with
        // AddCharge, starts each countdown with Arm, and ends the show with
        // BeginFadeOut (used by the SWAT team's demolition mission).
        bool manual = false;

        // true: the background is plain wallpaper everywhere instead of the
        // screen grab, so the caller can draw its own desktop icons (SetUnderlay).
        bool wallpaperBackground = false;
    };

    // Must run before the overlay is created so the overlay isn't captured.
    DesktopSnapshot TakeSnapshot();

    class DemolitionShow
    {
    public:
        DemolitionShow(dd::Overlay& overlay, const DesktopSnapshot& snapshot, const ShowOptions& options = {});

        void Update(float dt);
        bool Render(); // BeginDraw + Draw + EndDraw; false if the device was lost
        void Draw(ID2D1DeviceContext* dc); // draw the whole scene into a frame someone else began
        bool Done() const { return m_done; }

        // Drawn just above the background, below all the windows.
        void SetUnderlay(std::function<void(ID2D1DeviceContext*)> underlay) { m_underlay = std::move(underlay); }

        // ---- For manual mode (see ShowOptions::manual). Buildings are front-to-back.
        int BuildingCount() const { return static_cast<int>(m_buildings.size()); }
        D2D1_RECT_F BuildingRect(int i) const { return m_buildings[i].rect; }
        HWND BuildingHwnd(int i) const { return m_buildings[i].hwnd; }
        bool IsStanding(int i) const; // still up (including while its countdown runs)
        bool IsArmed(int i) const;    // countdown running
        // Good places for charges along the base of a building (on screen).
        std::vector<D2D1_POINT_2F> SuggestCharges(int i, int maxCount) const;
        void AddCharge(int i, D2D1_POINT_2F p); // a planted charge (idle LED blink)
        void Arm(int i);                        // start the countdown with the planted charges
        bool Settled() const;                   // every building down and no debris still flying
        void BeginFadeOut();                    // fade the scene away; Done() once it's gone
        float Fade() const { return m_fade; }   // 1 normally, falling to 0 while fading out

        // ---- Weapons (used by Army).
        // Frontmost standing window showing at (x, y), not counting the holes
        // already blown in it; -1 if it's open desktop there.
        int HitTest(float x, float y) const;
        // An explosion at (x, y). With building >= 0 it also blows a ragged
        // hole in that window: the chunks crumble away and fall to the floor.
        // Holes side by side (3 in a row across, or 4 stacked) cut through the
        // window and that vertical slice of it collapses; the rest stays up
        // until most of it is gone. (A slice becomes a building of its own, so
        // BuildingCount grows; existing indices don't change.)
        void Blast(float x, float y, float radius, int building);
        void Collapse(int i);         // bring a standing window down now (no countdown)
        float GroundY(float x) const; // top of the rubble on the floor under x
        float FloorY(float x) const { return FloorAt(x); } // the floor itself, ignoring rubble

    private:
        struct Building
        {
            enum class State { Standing, Charging, Collapsing, Gone };

            D2D1_RECT_F rect{};
            HWND hwnd = nullptr; // the real window it was captured from
            ComPtr<ID2D1Bitmap> bitmap;
            State state = State::Standing;
            float stateTime = 0.0f;
            float fall = 0.0f;
            float fallVel = 0.0f;
            float gravity = 800.0f;
            float tiltMax = 0.0f;
            float tilt = 0.0f;
            float rowH = 32.0f;
            int rows = 1;
            int rowsConsumed = 0;
            std::vector<D2D1_POINT_2F> charges;
            bool ledOn = false; // charge LEDs lit (a beep plays as they light)
            float hangTime = 0.3f; // pause after the first blast before the drop
            bool rumbling = false; // collapse rumble started
            std::vector<float> pile; // Rubble height per bin.
            ComPtr<ID2D1Bitmap1> canvas; // paintable copy of the bitmap, made on the first hit
            struct Crater { float x, y, r; };
            std::vector<Crater> craters; // holes blown in it (overlay coordinates)
            float damage = 0.0f;         // share of its area blown away (roughly)
            std::vector<std::pair<float, float>> gaps; // x ranges (overlay) whose slice has collapsed
            int hits = 0;
            float pileX0 = 0.0f;
            float pileBin = 6.0f;

            float W() const { return rect.right - rect.left; }
            float H() const { return rect.bottom - rect.top; }
        };

        struct Debris
        {
            ID2D1Bitmap* bitmap = nullptr;
            D2D1_RECT_F src{};
            float x = 0, y = 0, w = 0, h = 0;
            float vx = 0, vy = 0;
            float angle = 0, spin = 0; // degrees, degrees/second
            float age = 0;
            float scale = 1.0f; // < 1 once a chunk is crushed into the floor heap
            int building = 0;
        };

        struct Dust
        {
            float x = 0, y = 0, vx = 0, vy = 0;
            float radius = 0, growth = 0;
            float age = 0, life = 1, alpha = 0.5f;
            int shade = 0;
        };

        // A charge waiting for its turn in the firing sequence.
        struct PendingCharge
        {
            float x = 0, y = 0;
            float delay = 0; // seconds until it fires
        };

        struct Flash
        {
            float x = 0, y = 0, radius = 0;
            float age = 0, life = 0.3f; // age starts negative for a delayed flash
        };

        void BakeBackground(const DesktopSnapshot& snapshot);
        void DrawWallpaper(ID2D1DeviceContext* dc);
        void StartCharging(Building& b);
        void Detonate(int index);
        void UpdateBuilding(int index, float dt);
        void SpawnRow(int index, int row);
        void SpawnDust(const Building& b, int count, float yTop, float yBottom, float speed);
        void FireCharge(const PendingCharge& c);
        void UpdateDebris(float dt);
        void UpdateParticles(float dt);
        void BakeSettledDebris();
        float PileHeight(const Building& b, float x) const;
        void AddToPile(Building& b, float x, float width, float amount);
        // Where a piece of debris comes to rest (y of the top of the pile under x).
        float GroundAt(const Building& b, float x) const;
        void Settle(Building& b, Debris& d);
        // Floor mode: true if the heap under this chunk has no room left for it.
        bool FloorSpotFull(const Debris& d) const;
        float MaxFloorPile() const;
        float FloorAt(float x) const; // top of the taskbar / bottom of the work area

        // Partial collapse (see Blast).
        void TryCollapseSlice(int index, float x, float y, float craterR);
        void SliceOff(int index, float x0, float x1);
        static bool InGap(const Building& b, float x);
        static float GapWidth(const Building& b, float extra0 = 0.0f, float extra1 = 0.0f);

        void DrawBuilding(ID2D1DeviceContext* dc, const Building& b, const D2D1::Matrix3x2F& shake);
        void DrawCharges(ID2D1DeviceContext* dc, const Building& b, const D2D1::Matrix3x2F& shake, bool armed);
        void DrawDebris(ID2D1DeviceContext* dc, const Debris& d, const D2D1::Matrix3x2F& world);

        dd::Overlay& m_overlay;
        float m_scale = 1.0f;
        float m_width = 0, m_height = 0;

        ComPtr<ID2D1Bitmap> m_screen;      // Frozen screen grab.
        ComPtr<ID2D1Bitmap> m_wallpaper;   // May be null.
        ComPtr<ID2D1Bitmap1> m_background; // Desktop with wallpaper behind the windows.
        ComPtr<ID2D1Bitmap1> m_rubble;     // Settled debris, baked.
        std::vector<D2D1_RECT_F> m_taskbars;
        std::vector<D2D1_RECT_F> m_monitors;
        std::vector<D2D1_RECT_F> m_workAreas;
        std::vector<int> m_order; // building indices front to back (slices sit where their window was)
        ShowOptions m_options;
        std::vector<float> m_floorPile; // rubble height across the screen (floor mode)
        float m_floorBin = 6.0f;
        D2D1_COLOR_F m_desktopColor{};

        std::vector<Building> m_buildings; // Front-to-back.
        std::vector<Debris> m_debris;
        std::vector<Debris> m_toBake;
        std::vector<Dust> m_dust;
        std::vector<Flash> m_flashes;
        std::vector<PendingCharge> m_pending;
        std::vector<ComPtr<ID2D1Bitmap>> m_keepAlive; // bitmaps debris may still be drawn from

        size_t m_next = 0;          // Next building (index) to demolish.
        float m_nextStart = 1.0f;   // Time at which it starts.
        float m_time = 0.0f;
        float m_shakeTime = 0.0f;
        float m_endTimer = 0.0f;
        float m_fade = 1.0f;
        bool m_done = false;
        bool m_fadeRequested = false;
        std::function<void(ID2D1DeviceContext*)> m_underlay;

        // Sounds are declared before m_audio so the voices are torn down first.
        // Each list holds the WAV variants from the Sounds folder, or the
        // generated sounds if there are no WAVs.
        std::vector<dd::Sound> m_beeps;   // countdown beep
        std::vector<dd::Sound> m_bangs;   // explosions
        std::vector<dd::Sound> m_rumbles; // collapse rumbles
        std::vector<dd::Sound> m_impacts; // shell impact rumbles (Army)
        dd::Audio m_audio;

        ComPtr<ID2D1SolidColorBrush> m_brush;
        ComPtr<ID2D1RadialGradientBrush> m_dustBrush[3];
        ComPtr<ID2D1RadialGradientBrush> m_flashBrush;
    };
}
