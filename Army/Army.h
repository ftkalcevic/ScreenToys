// Army.h - army vehicles drive along the bottom of the screen and shell a
// frozen copy of the desktop: shots blow ragged holes in windows (the chunks
// crumble to the floor, and a window shot to pieces collapses) and knock
// desktop icons down to the bottom of the screen.
//
// The vehicles share one base class. Each kind says how far up the screen it
// can hit (Reach): the tank reaches about half way, the MLRS 75%, and the
// ICBM launcher anywhere on the screen.
#pragma once

#include "../Common/Overlay.h"
#include "../Common/Audio.h"
#include "../Demolition/Demolition.h"
#include "../Swat/DesktopIcons.h"

#include <memory>

namespace army
{
    class Army;

    // Drawing helpers shared by the vehicles (Vehicle.cpp).
    ComPtr<ID2D1PathGeometry> MakePolygon(ID2D1Factory* factory, const D2D1_POINT_2F* pts, int count);
    // Track run and road wheels in vehicle space (x forward, ground at y = 0,
    // track top at y = -13). tread: distance driven, unscaled.
    void DrawTracks(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, float halfLength, float tread, int wheels);
    // The ICBM, unscaled, lying along +x: tail (nozzle) at x = 0, nose at
    // x = kMissileLength, centred on y = 0 (Icbm.cpp). Drawn on the launcher
    // and in flight.
    constexpr float kMissileLength = 108.0f;
    constexpr float kMissileRadius = 6.0f;
    void DrawMissile(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, ID2D1Factory* factory);

    // ------------------------------------------------------------------
    // Vehicles
    // ------------------------------------------------------------------

    class Vehicle
    {
    public:
        explicit Vehicle(Army& army) : m_army(army) {}
        virtual ~Vehicle() = default;

        virtual void Update(float dt) = 0;
        virtual void Draw(ID2D1DeviceContext* dc) = 0;
        // How far up it can hit, as a share of the monitor's height above
        // the ground: tank 0.5, MLRS 0.75, ICBM 1.0.
        virtual float Reach() const = 0;
        virtual bool Airborne() const { return false; } // flies over the road: no lanes or queuing
        // Vehicles that park to fire (ICBM, artillery) say where, so others pick a different spot.
        virtual bool ParkSpot(float& x) const { (void)x; return false; }

        bool Gone() const { return m_gone; } // drove off the far side of the screen
        float X() const { return m_x; }
        float Dir() const { return m_dir; }
        float HalfLength() const { return m_half; } // scaled
        // Two lanes along the bottom of the screen so vehicles can pass each
        // other: 0 near (drawn in front), 1 far (drawn a little higher, behind).
        // Each direction has a home lane; a vehicle pulls into the other lane
        // to overtake, then back in.
        int Lane() const { return m_lane; }
        float LaneDepth() const { return m_laneT; } // 0..1, moving between lanes
        void ShiftBack(float d) { m_x -= m_dir * d; } // further back off the screen (spawning)

    protected:
        // Floor level under x (the bottom of the screen; vehicles drive through
        // the rubble, in front of it), smoothed so steps between monitors aren't a jolt.
        void FollowGround(float dt, float halfLength);
        bool NearFarEdge(float distance) const; // within 'distance' of the side it's heading for
        // Overtaking and spacing: changes lane to get past a slower or stopped
        // vehicle ahead when the other lane is free, otherwise slows behind it.
        float KeepDistance(float speed, float dt);
        void InitLane(); // home lane for the current direction

        Army& m_army;
        float m_x = 0.0f;    // centre, on the ground (overlay coordinates)
        float m_y = 0.0f;
        float m_dir = 1.0f;  // +1 driving right, -1 driving left
        float m_tilt = 0.0f; // degrees, following the slope of the rubble
        float m_half = 40.0f; // half its length, scaled
        int m_lane = 0, m_home = 0;
        float m_laneT = 0.0f;
        float m_waiting = 0.0f; // time held up behind someone
        bool m_gone = false;
    };

    class Tank : public Vehicle
    {
    public:
        explicit Tank(Army& army);
        void Update(float dt) override;
        void Draw(ID2D1DeviceContext* dc) override;
        float Reach() const override { return 0.5f; }

    private:
        enum class State { Drive, Aim, Recoil };
        struct Puff { float x, y, vx, vy, r, age, life; };

        D2D1::Matrix3x2F HullTransform() const;
        D2D1::Matrix3x2F TurretTransform() const;
        D2D1_POINT_2F Pivot() const;  // where the barrel meets the turret
        D2D1_POINT_2F Muzzle() const; // end of the barrel
        void Fire();
        bool LeavingSoon() const; // close to the far side: no more stopping to shoot

        State m_state = State::Drive;
        float m_speed = 60.0f;     // cruising speed
        float m_v = 0.0f;          // current speed
        float m_tread = 0.0f;      // distance travelled (wheel and track animation)
        float m_nextShot = 2.0f;
        float m_stateTime = 0.0f;
        float m_elevation = 0.15f; // barrel angle above horizontal (radians)
        float m_turretFace = 1.0f; // +1 turret facing right, -1 left
        float m_recoil = 0.0f;     // 1 just fired, easing back to 0
        float m_flash = 0.0f;      // muzzle flash time left
        D2D1_POINT_2F m_target{};
        std::vector<Puff> m_puffs;
    };

    // A rocket launcher on a tracked chassis: drives to a firing spot, raises
    // its launcher pod, fires a burst of 3 rockets half a second apart, lowers
    // the pod and moves on. 12 rockets, then it drives off. Reaches 75% of the
    // way up the screen.
    class Mlrs : public Vehicle
    {
    public:
        explicit Mlrs(Army& army);
        void Update(float dt) override;
        void Draw(ID2D1DeviceContext* dc) override;
        float Reach() const override { return 0.75f; }

    private:
        enum class State { Drive, Raise, Fire, Lower, Leave };

        D2D1::Matrix3x2F HullTransform() const;
        D2D1::Matrix3x2F PodTransform() const;
        D2D1_POINT_2F LaunchPoint() const; // front of the pod, where rockets come out
        float PodAngle() const;            // direction rockets leave in (screen radians)
        void PickStop();

        State m_state = State::Drive;
        float m_speed = 55.0f;
        float m_v = 0.0f;
        float m_tread = 0.0f;
        float m_stopX = 0.0f;
        float m_stateTime = 0.0f;
        float m_elevation = 0.0f;    // pod angle above the deck (radians)
        float m_podFace = 1.0f;      // +1 pod pointing right, -1 left
        float m_wantElevation = 0.6f;
        float m_fireTimer = 0.0f;
        float m_kick = 0.0f;         // little jolt as each rocket leaves
        int m_rockets = 12;
        int m_burstLeft = 0;
        D2D1_POINT_2F m_target{};
    };

    // A big 8-axle wheeled transporter-erector-launcher (styled on the
    // MZKT-79221) carrying one ICBM. Crawls in while loaded, puts its jacks
    // down, raises the missile upright and launches it; the missile climbs
    // off the top of the screen and comes back down anywhere. Then it lowers
    // the empty cradle and races off.
    class Icbm : public Vehicle
    {
    public:
        explicit Icbm(Army& army);
        void Update(float dt) override;
        void Draw(ID2D1DeviceContext* dc) override;
        float Reach() const override { return 1.0f; }

    private:
        enum class State { Drive, Deploy, Erect, Countdown, Launched, Stow, Retract, Leave };

        D2D1::Matrix3x2F HullTransform() const;
        D2D1::Matrix3x2F ErectorTransform() const; // cradle space: x along the missile from the hinge
        void DrawWheel(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float x) const;

        State m_state = State::Drive;
        float m_speed = 25.0f;      // loaded: slow
        float m_v = 0.0f;
        float m_tread = 0.0f;
        float m_stopX = 0.0f;
        float m_stateTime = 0.0f;
        float m_elevation = 0.0f;   // cradle angle (radians): 0 lying flat, pi/2 upright
        float m_jacks = 0.0f;       // 0 up, 1 down on the ground
        bool m_loaded = true;       // missile still aboard

    public:
        bool ParkSpot(float& x) const override { x = m_stopX; return true; }
    };

    // Mobile artillery (styled on the ARCHER 155 mm wheeled gun on its
    // articulated 6x6 chassis): drives a little way onto the screen, parks
    // with its spade down, and lobs 5 shells, one every 10 seconds, anywhere
    // on the screen. Then it stows the gun, turns round and leaves.
    class Artillery : public Vehicle
    {
    public:
        explicit Artillery(Army& army);
        void Update(float dt) override;
        void Draw(ID2D1DeviceContext* dc) override;
        float Reach() const override { return 1.0f; }
        bool ParkSpot(float& x) const override { x = m_stopX; return true; }

    private:
        enum class State { Drive, Deploy, Aim, Reload, Stow, Leave };

        D2D1::Matrix3x2F HullTransform() const;
        D2D1::Matrix3x2F GunTransform() const; // barrel space: x along the barrel from the trunnion
        D2D1_POINT_2F Muzzle() const;
        void PickNextTarget();
        void DrawWheel(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float x) const;

        State m_state = State::Drive;
        float m_speed = 45.0f;
        float m_v = 0.0f;
        float m_tread = 0.0f;
        float m_stopX = 0.0f;
        float m_stateTime = 0.0f;
        float m_elevation = 0.0f; // barrel angle (radians), 0 lying forward over the cab
        float m_spade = 0.0f;     // 0 up, 1 dug in
        float m_recoil = 0.0f;
        float m_flash = 0.0f;
        int m_shots = 5;
        D2D1_POINT_2F m_target{};
    };

    // A drone (styled on the MQ-9 Reaper): flies fast across the sky, fires
    // its one missile early in the pass and carries on off the far side.
    class Drone : public Vehicle
    {
    public:
        explicit Drone(Army& army);
        void Update(float dt) override;
        void Draw(ID2D1DeviceContext* dc) override;
        float Reach() const override { return 1.0f; }
        bool Airborne() const override { return true; }

    private:
        D2D1::Matrix3x2F BodyTransform() const;
        void Fire();

        float m_speed = 240.0f;
        float m_fireX = 0.0f;   // fires once it gets here
        float m_time = 0.0f;
        float m_prop = 0.0f;    // propeller angle
        bool m_loaded = true;   // missile still under the wing
    };

    // ------------------------------------------------------------------
    // The battlefield
    // ------------------------------------------------------------------

    class Army
    {
    public:
        Army(dd::Overlay& overlay, const demo::DesktopSnapshot& snapshot);

        void Update(float dt);
        bool Render();
        void OnCommand(UINT command);
        void BeginExit();               // fade back to the real desktop
        bool Done() const { return m_show->Done(); }

        static constexpr UINT kCmdTank = 200;
        static constexpr UINT kCmdRockets = 201;
        static constexpr UINT kCmdIcbm = 202;
        static constexpr UINT kCmdDrone = 203;
        static constexpr UINT kCmdArtillery = 204;

        // ---- For the vehicles.
        float Scale() const { return m_scale; }
        float Width() const { return m_width; }
        float GroundY(float x) const;   // top of the rubble on the floor (top of the taskbar) under x
        float FloorY(float x) const;    // the bottom of the screen (top of the taskbar), ignoring rubble: vehicles drive here
        D2D1_RECT_F MonitorAt(float x) const;
        // Something worth shooting within reach: a visible part of a window
        // or a desktop icon. reach is a share of the monitor height above the ground.
        // anywhere: no reach or range limit, any monitor.
        bool PickTarget(D2D1_POINT_2F from, float reach, D2D1_POINT_2F& target, bool anywhere = false) const;
        // A target for the ICBM: anything showing anywhere, or failing that a
        // random spot on a random monitor.
        D2D1_POINT_2F PickAnyTarget(D2D1_POINT_2F from) const;
        // Free road ahead of v: distance to the nearest vehicle in front going
        // the same way (bumper to bumper), or a large number.
        float ClearanceAhead(const Vehicle& v, int lane) const;
        // Room in 'lane' for v to pull in beside where it is now.
        // ignoreOncoming: only same-direction traffic counts (after waiting a while).
        bool LaneClear(const Vehicle& v, int lane, bool ignoreOncoming = false) const;
        // Distance from x to the nearest firing spot another parked vehicle
        // (ICBM launcher, artillery) coming in the same way has picked (large if none).
        float NearestParkSpot(float x, float dir) const;
        void AddSmoke(float x, float y, float vx, float vy, float r, float life);
        // Launch velocity for a shell from 'from' to land on 'to' at 'speed'.
        D2D1_POINT_2F LaunchVelocity(D2D1_POINT_2F from, D2D1_POINT_2F to, float speed) const;
        void FireShell(D2D1_POINT_2F from, D2D1_POINT_2F to, float speed, float blastRadius);
        // A rocket leaving along 'angle' (screen radians), curving onto 'to'.
        void FireRocket(D2D1_POINT_2F from, float angle, D2D1_POINT_2F to, float blastRadius);
        // The ICBM leaving its launcher upright, tail at 'from': it climbs off
        // the top of the screen, then its warhead comes down on 'to'.
        void FireMissile(D2D1_POINT_2F from, D2D1_POINT_2F to, float blastRadius);
        void PlayFire(float volume, float pitch);
        ID2D1SolidColorBrush* Brush() const { return m_brush.Get(); }
        ID2D1StrokeStyle* Round() const { return m_round.Get(); }
        ID2D1Factory* Factory() const;

    private:
        struct Shell
        {
            D2D1_POINT_2F pos{}, vel{}, target{};
            float t = 0.0f, flight = 1.0f; // time so far, time to target
            float radius = 26.0f;
        };
        struct Rocket
        {
            D2D1_POINT_2F p0{}, p1{}, p2{}; // curved path: launch, along the pod, target
            D2D1_POINT_2F pos{}, dir{};     // current position and heading
            float t = 0.0f, flight = 1.0f;
            float smokeTimer = 0.0f;
            float radius = 30.0f;
        };
        struct Missile
        {
            enum class Phase { Eject, Boost, Away, Reentry } phase = Phase::Eject;
            D2D1_POINT_2F pos{};      // tail of the missile (Eject, Boost) or the warhead (Reentry)
            D2D1_POINT_2F start{};    // where the warhead comes back in
            D2D1_POINT_2F target{};
            float vy = 0.0f;          // climbing speed (negative is up)
            float t = 0.0f;           // time in this phase
            float smokeTimer = 0.0f;
            float radius = 150.0f;
        };
        struct Boom // the warhead's fireball, flash and shock ring
        {
            float x = 0, y = 0, r = 0, age = 0;
        };
        struct Smoke
        {
            float x = 0, y = 0, vx = 0, vy = 0, r = 0, age = 0, life = 1;
        };
        struct FallingIcon
        {
            ComPtr<ID2D1Bitmap> bitmap;
            float x = 0, y = 0, w = 0, h = 0; // centre and size
            float vx = 0, vy = 0, angle = 0, spin = 0;
            int bounces = 0;
            bool landed = false;
        };

        void SpawnVehicle(int kind = -1); // 0 tank, 1 rocket launcher, 2 ICBM launcher, 3 drone, 4 artillery, -1 random
        void Impact(float x, float y, float radius);
        void UpdateMissiles(float dt);
        void DrawMissiles(ID2D1DeviceContext* dc);
        void UpdateRockets(float dt);
        void DrawRockets(ID2D1DeviceContext* dc);
        int IconAt(float x, float y) const; // visible (not covered, not knocked off) icon at a point
        void KnockIcon(int index, float fromX);
        void UpdateIcons(float dt);
        void DrawIcons(ID2D1DeviceContext* dc);
        void DrawShells(ID2D1DeviceContext* dc);

        dd::Overlay& m_overlay;
        float m_scale = 1.0f;
        float m_width = 0.0f, m_height = 0.0f;
        std::vector<D2D1_RECT_F> m_monitors;
        std::unique_ptr<demo::DemolitionShow> m_show;
        swat::DesktopIcons m_icons;
        std::vector<std::unique_ptr<Vehicle>> m_vehicles;
        std::vector<Shell> m_shells;
        std::vector<Rocket> m_rockets;
        std::vector<Smoke> m_smoke;
        std::vector<Missile> m_missiles;
        std::vector<Boom> m_booms;
        std::vector<FallingIcon> m_fallen;
        float m_nextVehicle = 1.0f;          // until the next vehicle joins the convoy
        // The window everyone is concentrating fire on (-1: pick one). Chosen
        // when a vehicle next looks for a target, hence mutable.
        mutable int m_focus = -1;
        int PickFocus(D2D1_POINT_2F from, float reach) const;
        bool m_exiting = false;

        ComPtr<ID2D1SolidColorBrush> m_brush;
        ComPtr<ID2D1StrokeStyle> m_round;

        // Sounds are declared before m_audio so the voices are torn down first.
        std::vector<dd::Sound> m_fire;   // cannon (WAVs from the Sounds folder, or generated)
        std::vector<dd::Sound> m_launch; // rocket launch
        std::vector<dd::Sound> m_icbmLaunch;
        std::vector<dd::Sound> m_icbmImpact;
        dd::Audio m_audio;
    };
}
