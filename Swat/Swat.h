// Swat.h - a SWAT team that patrols the tops of your windows, rappels down
// their sides, throws grappling hooks up to higher windows and falls when the
// window under their boots moves away or closes.
#pragma once

#include "../Common/Overlay.h"
#include "../Common/WindowEnum.h"
#include "../Common/D2DHelpers.h"
#include "../Common/Audio.h"
#include "../Demolition/Demolition.h"
#include "DesktopIcons.h"

#include <memory>

namespace swat
{
    struct WinRect
    {
        HWND hwnd = nullptr;
        D2D1_RECT_F r{}; // Overlay coordinates.
    };

    // A stretch of ledge an agent can stand on: the visible part of a window's
    // top edge, or the floor (bottom of a monitor's work area, hwnd == null).
    struct Surface
    {
        HWND hwnd = nullptr;
        float y = 0, x0 = 0, x1 = 0;
        bool leftEdge = false;  // x0 is the window's real left edge (a drop / corner).
        bool rightEdge = false; // x1 is the window's real right edge.
        int icon = -1;          // desktop icon index when this is the top of an icon
    };

    // Snapshot of the desktop geometry, rebuilt every frame.
    class World
    {
    public:
        // frozen: use these windows instead of the live ones (the demolition scene).
        // extra: more ledges to add, such as the tops of desktop icons.
        void Refresh(HWND exclude, POINT origin, float scale,
            const std::vector<WinRect>* frozen = nullptr, const std::vector<Surface>* extra = nullptr);

        const WinRect* Find(HWND hwnd) const;
        int ZIndex(HWND hwnd) const; // 0 = front; INT_MAX for the floor / unknown.
        // Surface belonging to 'hwnd' (null = floor) at height y that contains x.
        const Surface* SurfaceAt(HWND hwnd, float y, float x) const;
        // Highest surface strictly below y that contains x.
        const Surface* HighestBelow(float x, float y) const;
        // First surface crossed moving down from y0 to y1 at x.
        const Surface* Crossing(float x, float y0, float y1) const;
        // Frontmost window in front of z-level 'aboveZ' that covers the point.
        const WinRect* WallAt(float x, float y, int aboveZ) const;

        const std::vector<Surface>& Surfaces() const { return m_surfaces; }
        const std::vector<D2D1_RECT_F>& Monitors() const { return m_monitors; }
        const std::vector<D2D1_RECT_F>& WorkAreas() const { return m_work; }
        float Bottom() const { return m_bottom; }

    private:
        std::vector<WinRect> m_windows; // Front-to-back.
        std::vector<Surface> m_surfaces;
        std::vector<D2D1_RECT_F> m_monitors;
        std::vector<D2D1_RECT_F> m_work;
        float m_bottom = 0;
    };

    struct Agent
    {
        enum class State { Rappel, Walk, Aim, Land, Fall, Throw, Climb,
            Extract, Insert, Plant,          // demolition mission: winched up, fast-rope in, plant a charge
            Hide, Caught, Escort, Boarding }; // bad guy: behind an icon, hands up, lowered to the street, into the van

        State state = State::Fall;
        float x = 0, y = 0;     // Feet position, overlay coordinates.
        float face = 1;         // +1 facing right, -1 facing left.
        float speed = 60;
        float vx = 0, vy = 0;
        float stateTime = 0;
        float duration = 0;     // For timed states.
        float phase = 0;        // Animation phase.
        float cooldown = 0;     // Delay before another climb.

        // Heading for a corner of a window above, to hook onto it and climb.
        bool seeking = false;
        HWND seekHwnd = nullptr;
        bool seekLeft = true;   // left or right corner of that window
        float seekTime = 0;

        // What we're standing on.
        HWND hwnd = nullptr;    // null = floor
        float relX = 0;         // x relative to the window's left edge
        float floorY = 0;

        // Rope anchor (relative to a window's top-left, or absolute if anchorHwnd is null).
        bool hasRope = false;
        bool ropeOnWall = true; // false when dropping in from the top of the screen
        HWND anchorHwnd = nullptr;
        float anchorRelX = 0, anchorRelY = 0;
        float anchorX = 0, anchorY = 0; // resolved each frame
        float stepX = 0;                // where to step off after climbing (relative to anchor)
        float push = 0;                 // rappel push-off distance
        float tint = 0;                 // small per-agent colour variation
        bool jumping = false;           // a deliberate jump (tucked pose) rather than a fall

        // Demolition mission.
        int task = -1;                  // index into Team::m_tasks
        float targetY = 0;              // feet height to stop at when planting
        bool planted = false;
        int iconTarget = -1;            // being airlifted onto this desktop icon (icon play)
        int seekIcon = -1;              // normal mode: walking to this icon to hook onto it and climb up

        // Chase game.
        bool bad = false;               // the bad guy (different colours and rope)
        float perf = 1.0f;              // 1.2 for the bad guy: 20% better at everything
        bool running = false;           // chasing (SWAT) or fleeing (bad guy): sprinting, no dawdling
        float chaseHold = 0;            // just turned round at a dead end: don't steer for a moment
        int hideIcon = -1;              // icon he's hiding behind
        float hideCooldown = 0;         // can't hide again until this runs out
        float fade = 1.0f;              // drawing opacity (fades out climbing into the van)
        bool onStreet = false;          // caught and lowered to the bottom of the screen
        bool escorting = false;         // SWAT: walking the caught bad guy to the van, hand on his shoulder

        // Grappling hook throw (State::Throw).
        static constexpr int kRopePoints = 18;
        int throwPhase = 0;             // 0 wind-up, 1 hook in flight, 2 pulling taut, 3 reeling in a miss, 4 bouncing on landing
        int hookBounces = 0;
        float throwT = 0;               // time in the current throw phase
        int throwMisses = 0;
        float hookX = 0, hookY = 0;     // hook position (overlay coords)
        float hookVX = 0, hookVY = 0;
        float hookLandDX = 0;           // where the hook should land, relative to the corner x
        float hookCatchX = 0;           // where it actually landed, relative to the corner x
        float ropeLen = 0;              // rope paid out
        D2D1_POINT_2F rope[kRopePoints] = {};
        D2D1_POINT_2F ropePrev[kRopePoints] = {};
    };

    class Team
    {
    public:
        Team(dd::Overlay& overlay, int count);
        void Update(float dt);
        bool Render();
        void OnCommand(UINT command); // tray menu command ids (0 = none)

        static constexpr UINT kCmdDemolish = 100;
        static constexpr UINT kCmdRestore = 101;

    private:
        void Spawn(Agent& a);
        void SetStanding(Agent& a, const Surface& s, float x);
        void StartFall(Agent& a, float vx, float vy);
        void StartRappel(Agent& a, HWND hwnd, float anchorX, float anchorY, float faceToWall);
        void StartClimb(Agent& a, HWND hwnd, float cornerX, float cornerY, float faceToWall);
        void SetAnchor(Agent& a, HWND hwnd, float ax, float ay);
        bool ResolveAnchor(Agent& a);
        void AtLedgeEnd(Agent& a, const Surface& s, float dir);
        bool TryClimbFromBelow(Agent& a, float prevX);
        bool PickClimbTarget(Agent& a, const Surface& standing);
        bool UpdateSeek(Agent& a, float prevX, const Surface& standing);
        void UpdateThrow(Agent& a, float dt);
        void PlayClank(float impactSpeed);
        void LaunchHook(Agent& a);
        void StepRope(Agent& a, D2D1_POINT_2F hand, float dt);
        D2D1_POINT_2F NearHand(const Agent& a) const;
        void DrawHook(ID2D1DeviceContext* dc, D2D1_POINT_2F eye, float angle);

        // Demolition mission.
        enum class Mission { None, Planting, Playing, Ending };
        struct PlantTask
        {
            int building = -1;
            D2D1_POINT_2F pt{};
            int agent = -1;
            bool done = false;
        };
        void StartMission();
        void RestoreDesktop();
        void UpdateMission(float dt);
        void UpdateTrayMenu();
        void RefreshWorld();
        bool IsFree(size_t index) const;
        void AssignTasks();
        void StartExtract(Agent& a);
        float MonitorTopAt(float x) const;
        // Leap to another desktop icon. dir: +1/-1 only icons that way, 0 either way.
        bool TryJump(Agent& a, int fromIcon, float dir, float maxRise);
        // Icon play: get an agent who isn't on an icon back onto one (jump, or
        // winched up and dropped onto one).
        void GoToIcon(Agent& a);
        const Surface* IconSurface(int icon) const;
        // Normal mode, on the floor: jump up to an icon, or head for one to climb.
        bool HeadForIcon(Agent& a, const Surface& standing);
        bool UpdateIconSeek(Agent& a, float prevX, const Surface& standing);
        // Play: from an icon, jump (or grapple up the column) to another icon or
        // onto a window; from a window, jump onto an icon.
        bool PlayHop(Agent& a, const Surface& standing);
        void LeapTo(Agent& a, float tx, float ty); // ballistic jump landing at (tx, ty)

        // Chase game (Chase.cpp): one bad guy at a time, the team chases him,
        // a touch catches him and the police van takes him away.
        struct Van
        {
            bool active = false;
            int stage = 0;       // 0 driving in, 1 waiting (door open), 2 closing up, 3 driving off
            float x = 0;         // rear bumper, overlay coordinates
            float y = 0;         // road (top of the taskbar)
            float dir = 1;       // +1 driving right, -1 driving left
            float speed = 0;
            float stopX = 0;
            float door = 0;      // 0 shut .. 1 open
            float t = 0;         // time in this stage
            float left = 0, right = 0; // the monitor it's driving across
        };
        void UpdateBadGuy(float dt);
        void SpawnBadGuy();
        void UpdateChase(float dt);
        void UpdateCaught(float dt);
        bool FleeJump(Agent& a, const Surface& standing);
        void StartCatch(Agent& catcher);
        void UpdateEscort(float dt);   // keeps the escorting agent beside the bad guy
        void ReleaseEscort();          // back to normal duties
        void UpdateVan(float dt);
        void DrawVan(ID2D1DeviceContext* dc);
        const Agent* NearestSwat(float x, float y, float* dist) const;
        float StreetAt(float x) const; // bottom of the work area (top of the taskbar) under x
        float BadGuySpawnX(const D2D1_RECT_F& mon) const;

        void UpdateAgent(Agent& a, float dt);
        void UpdateStanding(Agent& a, float dt);
        void DrawAgent(ID2D1DeviceContext* dc, const Agent& a);

        dd::Overlay& m_overlay;
        World m_world;
        std::vector<Agent> m_agents;
        std::vector<float> m_spawnDelay;
        float m_scale = 1.0f;

        Mission m_mission = Mission::None;
        std::unique_ptr<demo::DemolitionShow> m_show;
        DesktopIcons m_icons;      // demolition mission: icons drawn on the frozen scene
        DesktopIcons m_liveIcons;  // normal mode: positions of the real icons, re-read every few seconds
        float m_iconTimer = 0.0f;
        int m_lastIconCount = -1;
        std::vector<PlantTask> m_tasks;
        int m_target = -1;        // building currently being wired up
        float m_armDelay = 0.0f;
        float m_playTime = 0.0f;
        std::vector<WinRect> m_frozen;
        std::vector<Surface> m_iconSurfaces;

        Agent m_bad;
        bool m_badActive = false;
        float m_badDelay = 8.0f;  // until the next bad guy shows up
        Van m_van;
        int m_escort = -1;        // index of the agent escorting the bad guy, or -1
        ComPtr<IDWriteFactory> m_dwrite;
        ComPtr<IDWriteTextFormat> m_vanFont;

        ComPtr<ID2D1SolidColorBrush> m_brush;
        ComPtr<ID2D1StrokeStyle> m_round;

        // Sounds are declared before m_audio so the voices are torn down first.
        std::vector<dd::Sound> m_clanks; // WAVs from the Sounds folder, or generated
        dd::Audio m_audio;
    };
}
