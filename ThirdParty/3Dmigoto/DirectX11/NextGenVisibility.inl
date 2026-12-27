// Included inside VRPose after NativeVisibilityCoverage.inl.
// Next-Gen counterpart of the main world list coverage. The native look hooks
// are not ported, so the engine camera keeps facing the body: turn this one
// frustum to the tracked head as well as widening it to both eyes. Anything
// unexpected leaves Metro's own frustum untouched.
namespace NextGenVisibility {
using BuildFn = uintptr_t (__fastcall *)(void *, const float *, unsigned);
static BuildFn original = nullptr;
static volatile LONG narrowCamera = 0;   // F2: native camera frustum, for comparison
constexpr DWORD kBuild = 0x939910, kWorldListReturn = 0x863578;
// The engine also keeps one frustum for its active camera, built by two view
// constructors and used by lights, ambient boxes and sixteen other places.
constexpr DWORD kCameraReturnA = 0x6C3893, kCameraReturnB = 0x6C4FEF;
constexpr DWORD kCameraView = 0xFC11B0, kCameraProjection = 0xFC11F0, kCameraViewProjection = 0xFC1230;
constexpr DWORD kView = 0xFD7120, kProjection = 0xFD7160, kViewProjection = 0xFD71A0;

static uintptr_t __fastcall Build(void *out, const float *vp, unsigned mask)
{
	BYTE *base = NextGen::Image();
	__declspec(align(16)) float widened[16];
	bool use = false;
	const auto caller = static_cast<BYTE *>(_ReturnAddress()) - base;
	const bool worldList = caller == kWorldListReturn && mask == 0x1F
		&& vp == reinterpret_cast<const float *>(base + kViewProjection);
	const bool camera = (caller == kCameraReturnA || caller == kCameraReturnB) && mask == 0x3F
		&& vp == reinterpret_cast<const float *>(base + kCameraViewProjection);
	if ((worldList || (camera && !narrowCamera)) && G && G->vrStereoParamsValid && G->vrHeadRotationValid && !IsCinemaFrame()) {
		const float *view = reinterpret_cast<const float *>(base + (camera ? kCameraView : kView));
		const float *projection = reinterpret_cast<const float *>(base + (camera ? kCameraProjection : kProjection));
		use = NativeVisibilityCoverage::Widen(view, projection, vp, G->vrEyeProjection4x4, widened);
		if (use) {
			float rotation[9];
			NativeCameraCredits::FollowView(view, G->vrHeadRotation3x3, rotation);
			NativeVisibilityCoverage::Reorient(view, rotation, widened);
		}
		static volatile LONG seen[2][2] = {};
		if (InterlockedIncrement(&seen[camera][use]) == 1) {
			const float *p = projection;
			NextGen::Log("visibility: first %s %s frustum, projection %.4f %.4f %.5f %.5f %.5f %.5f %.5f\n",
				use ? "widened" : "REJECTED", camera ? "camera" : "world list", p[0], p[5], p[8], p[9], p[10], p[11], p[14]);
		}
	}
	return original(out, use ? widened : vp, mask);
}

// Metro hides objects and lights by comparing their bounds with a read-back
// depth image. That image is rendered from the tracked eye, but the bounds are
// projected with the engine's flat camera, so the answer is close to random and
// changes between frames: lights flash and objects pop. Legacy has the same six
// tests (826B50 for objects, plus the light and water variants). Every caller
// treats a nonzero result as visible.
static volatile LONG depthCulling = 0;   // 0 = everything the frustum admits
using DepthTestFn = int (__fastcall *)(void *, void *, void *, void *);
template <int N> struct DepthTest {
	static DepthTestFn original;
	static int __fastcall Hook(void *context, void *bounds, void *c, void *d)
	{
		return depthCulling ? original(context, bounds, c, d) : 1;
	}
};
template <int N> DepthTestFn DepthTest<N>::original = nullptr;

template <int N> static bool HookDepthTest(DWORD rva, const BYTE *prologue, size_t length)
{
	BYTE *function = NextGen::Image() + rva;
	if (memcmp(function, prologue, length)) {
		NextGen::Log("depth culling: signature mismatch at +%X\n", rva);
		return false;
	}
	SIZE_T id = 0;
	const DWORD error = cHookMgr.Hook(&id, reinterpret_cast<LPVOID *>(&DepthTest<N>::original),
		function, DepthTest<N>::Hook);
	if (error || !DepthTest<N>::original)
		NextGen::Log("depth culling: hook failed at +%X (err=0x%x)\n", rva, error);
	return !error && DepthTest<N>::original;
}

static void InstallDepthTests()
{
	static const BYTE object[] = { 0x48,0x8B,0xC4,0x48,0x89,0x58,0x18,0x55,0x56,0x57,0x48,0x8D,0x68,0xA1 };
	static const BYTE light[] = { 0x48,0x8B,0xC4,0x48,0x89,0x48,0x08,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x55 };
	static const BYTE water[] = { 0x48,0x8B,0xC4,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x56,0x41,0x57,0x48,0x8D,0xA8 };
	const int installed = HookDepthTest<0>(0x8824A0, object, sizeof(object))
		+ HookDepthTest<1>(0x882B60, light, sizeof(light))
		+ HookDepthTest<2>(0x884040, light, sizeof(light))
		+ HookDepthTest<3>(0x885310, light, sizeof(light))
		+ HookDepthTest<4>(0x886940, light, sizeof(light))
		+ HookDepthTest<5>(0x881350, water, sizeof(water));
	NextGen::Log("depth culling: %d of 6 tests bypassed\n", installed);
}

static void Install()
{
	static bool attempted = false;
	if (attempted) return;
	attempted = true;
	InstallDepthTests();
	static const BYTE prologue[] = {
		0x48,0x81,0xEC,0x88,0x00,0x00,0x00,0x0F,0x29,0x74,0x24,0x70,0x45,0x33,0xC9 };
	BYTE *base = NextGen::Image();
	const BYTE *call = base + kWorldListReturn - 5;
	if (memcmp(base + kBuild, prologue, sizeof(prologue)) || call[0] != 0xE8
		|| call + 5 + *reinterpret_cast<const INT32 *>(call + 1) != base + kBuild) {
		NextGen::Log("visibility: signature mismatch, native frustum kept\n");
		return;
	}
	SIZE_T id = 0;
	const DWORD error = cHookMgr.Hook(&id, reinterpret_cast<LPVOID *>(&original), base + kBuild, Build);
	NextGen::Log("visibility: hook %s (err=0x%x)\n", !error && original ? "installed" : "FAILED", error);
}
}
