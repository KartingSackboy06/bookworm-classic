using System.Collections.Generic;
using JeffLib;
using SexyFramework.PIL;

namespace ZumasRevenge;

// Native memory helpers for the ball sweep (Ball.SweepOld). The C++ runtime has no garbage collector, so freeing an object is a
// plain `delete`. The bodies below are empty on purpose: Cs2Cpp replaces them with native bodies (BodyOverrides "ZumaMem.*" in
// Cs2Cpp/Program.cs). Only call these for objects nothing else can reach.
public static class ZumaMem
{
	public static void FreeBall(Ball b)
	{
	}

	public static void FreeCompList(List<Component> l)
	{
	}

	public static void FreeGapList(List<GapInfo> l)
	{
	}

	public static void FreeIntArray(int[] a)
	{
	}

	public static void FreeOverlay(ElectricExplodeOverlay o)
	{
	}

	public static void FreeParticle(Particle p)
	{
	}

	public static void FreeColorKeyManager(ColorKeyManager m)
	{
	}

	public static void FreeDeflectorMap(Dictionary<Deflector, DeflectorCollInfo> m)
	{
	}

	public static void FreeKeyFrameList(List<LifetimeSettingKeyFrame> l)
	{
	}

	public static void FreeTimeline(List<ColorKeyTimeEntry> l)
	{
	}

	// debug-only log line for code inside classes where `System.Console` does not resolve (e.g. SexyFramework.PIL.System)
	public static void Log(string s)
	{
	}

	public static void FreeLifetime(LifetimeSettings s)
	{
	}

	public static void FreeKeyFrame(LifetimeSettingKeyFrame k)
	{
	}

	// the ball sweep is only switched on in ZUMA_DEBUG builds until a debug soak has proven it safe (native body returns false in release)
	public static bool SweepEnabled()
	{
		return false;
	}

	// debug builds: heap use + top allocation sites to log.txt (the release build prints nothing for these tags)
	public static void Report(string tag)
	{
	}
}
