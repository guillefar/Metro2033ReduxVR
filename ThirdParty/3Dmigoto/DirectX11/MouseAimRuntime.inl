// Keyboard and mouse mode, included inside namespace VRPose after the native
// weapon pose code. MouseAim.h holds the math and describes the control split.
static float sMouseAimSights = 0.f; // input/present thread only

static bool GameWindowFocused()
{
	const HWND window = GetForegroundWindow();
	DWORD process = 0;
	if (window) GetWindowThreadProcessId(window, &process);
	return process == GetCurrentProcessId();
}

static void ResetMouseAim()
{
	sMousePitch.store(0.f, std::memory_order_relaxed);
	sMouseSighted.store(false, std::memory_order_relaxed);
	sMouseAimSights = 0.f;
}

// F8 switches between the VR controllers and keyboard/mouse. F7 recenters
// while no controller can do it. Both act once per press.
static void PollMouseAimKeys()
{
	static bool toggleDown = false, recenterDown = false;
	const bool focused = GameWindowFocused();
	const bool toggle = focused && (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
	const bool recenter = focused && (GetAsyncKeyState(VK_F7) & 0x8000) != 0;
	if (toggle && !toggleDown) {
		const bool enable = !VRMenu::MouseAimActive();
		VRMenu::SetMouseAim(enable);
		ResetMouseAim();
		InterlockedExchangePointer(&sTwoHandGripWeapon, nullptr);
		InterlockedExchange(&sAimingNow, 0);
		RecenterAiming();
		CompatibilityLog("mouse_aim=%d\n", enable ? 1 : 0);
	} else if (recenter && !recenterDown && VRMenu::MouseAimActive()) {
		ResetMouseAim();
		RecenterAiming();
	}
	toggleDown = toggle;
	recenterDown = recenter;
}

// Replaces the controller part of UpdateControllerInput. Metro itself reads
// the keyboard and mouse; only the state derived from the hands is needed.
static void UpdateMouseAimInput()
{
	const bool aim = GameWindowFocused() && (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0
		&& IsGameplayModeActive() && !IsNativeMenuInputActive() && !IsPauseMenuExpected()
		&& !VRMenu::IsOpen() && !IsCinemaFrame() && !ScriptedHandPerformanceActive()
#if defined(METRO_WEAPON_HOLSTER)
		&& !IsNativePrimaryEmptyForFreeHand()
#endif
		;
	sMouseSighted.store(aim, std::memory_order_relaxed);
	IsWeaponNearFace(); // refreshes the scope state from sMouseSighted
	LONG scope = 1000;
#if defined(METRO_WEAPON_HOLSTER) && defined(METRO_CONTROLLER_GRIP_HANDS)
	if (aim) scope = TrackedScopeMagnification();
#endif
	InterlockedExchange(&sRequestedScopeScaleMilli, scope);
	InterlockedExchange(&sAimingNow, aim ? 1 : 0);
}

// Publish both virtual hands beside the real poses of this frame, so every
// existing consumer (weapon mount, reticle, shots, hands) reads one source.
static void PublishMouseAimPoses()
{
	if (!VRMenu::MouseAimActive()) return;
	auto& weapon = sFrameRenderPoses[MouseAim::WeaponDevice];
	auto& support = sFrameRenderPoses[MouseAim::SupportDevice];
	weapon = {}; support = {};
	const auto& hmd = sFrameRenderPoses[vr::k_unTrackedDeviceIndex_Hmd];
	if (!sFrameRenderPosesValid || !hmd.bPoseIsValid || !G->vrReferenceRotationCaptured) return;

	static ULONGLONG previous = 0;
	const ULONGLONG now = GetTickCount64();
	const float seconds = previous && now - previous < 250 ? (now - previous) * .001f : 0.f;
	previous = now;
	const bool sighted = sMouseSighted.load(std::memory_order_relaxed);
	const float step = seconds / MouseAim::AimSeconds;
	sMouseAimSights = sighted ? (std::min)(1.f, sMouseAimSights + step)
		: (std::max)(0.f, sMouseAimSights - step);

	MouseAim::Input in = {};
	memcpy(in.head, hmd.mDeviceToAbsoluteTracking.m, sizeof(in.head));
	memcpy(in.body, G->vrReferenceRotation3x3, sizeof(in.body));
	in.pitch = sMousePitch.load(std::memory_order_relaxed);
	in.sights = sMouseAimSights;
	const float units = GetTrackingWorldScale();
	in.eyeRight = G->vrStereoParamsValid && units > 0 ? G->vrEyeOffsetView[1][0] / units : .032f;
	if (!std::isfinite(in.eyeRight) || in.eyeRight < .02f || in.eyeRight > .045f) in.eyeRight = .032f;
	float palm[3] = {};
	AcquireSRWLockShared(&sNativeWeaponPalmLock);
	const bool palmValid = sNativeWeaponPalmFrame != ~0u && G->frame_no - sNativeWeaponPalmFrame <= 2;
	if (palmValid) for (unsigned i = 0; i < 3; ++i) palm[i] = sNativeWeaponPalm[4*i+3];
	ReleaseSRWLockShared(&sNativeWeaponPalmLock);
	float target[3];
	MouseAim::SightGrip(palmValid, palm, units, GetHeldGunScale(), target);
	// Metro's aim-in animation carries the palm there; never jump with it.
	static float settled[3] = { 0.f, -.08f, -.30f };
	const float follow = (std::min)(1.f, seconds / .05f);
	for (unsigned i = 0; i < 3; ++i) settled[i] += (target[i] - settled[i]) * follow;
	memcpy(in.sightGrip, settled, sizeof(settled));

	float rotation[9], grip[3], device[12];
	MouseAim::Aim(in, rotation, grip);
	MouseAim::DevicePose(rotation, grip, device);
	memcpy(weapon.mDeviceToAbsoluteTracking.m, device, sizeof(device));
	weapon.bPoseIsValid = weapon.bDeviceIsConnected = true;
	weapon.eTrackingResult = vr::TrackingResult_Running_OK;

	// Resting support hand. While a gun is out Metro's own animated hand is
	// attached to it instead (ApplyNativeSupportHand).
	static const float rest[3] = { -.16f, -.34f, -.36f };
	float position[3];
	for (unsigned i = 0; i < 3; ++i)
		position[i] = in.head[4*i+3] + in.body[3*i]*rest[0] + in.body[3*i+1]*rest[1] + in.body[3*i+2]*rest[2];
	MouseAim::DevicePose(in.body, position, device);
	memcpy(support.mDeviceToAbsoluteTracking.m, device, sizeof(device));
	support.bPoseIsValid = support.bDeviceIsConnected = true;
	support.eTrackingResult = vr::TrackingResult_Running_OK;

	// A few samples of the settled sight offset, to check guns from a log.
	static bool logged = false;
	static unsigned logs = 0;
	if (!sighted) logged = false;
	else if (!logged && sMouseAimSights >= 1.f && logs < 40) {
		static ULONGLONG since = 0;
		static bool waiting = false;
		if (!waiting) { waiting = true; since = now; }
		else if (now - since > 500) {
			waiting = false; logged = true; ++logs;
			CompatibilityLog("mouse_sights palm=%.4f,%.4f,%.4f valid=%d grip=%.4f,%.4f,%.4f units=%.3f pitch=%.3f\n",
				palm[0], palm[1], palm[2], palmValid ? 1 : 0,
				in.sightGrip[0], in.sightGrip[1], in.sightGrip[2], units, in.pitch);
		}
	}
}
