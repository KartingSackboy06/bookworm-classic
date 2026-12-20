using System;

namespace Microsoft.Xna.Framework;

public enum DisplayOrientation { Default = 0, LandscapeLeft = 1, LandscapeRight = 2, Portrait = 4 }

public class GameTime
{
	public TimeSpan TotalGameTime;
	public TimeSpan ElapsedGameTime;
	public bool IsRunningSlowly;

	public GameTime()
	{
		TotalGameTime = TimeSpan.Zero;
		ElapsedGameTime = TimeSpan.Zero;
		IsRunningSlowly = false;
	}

	public GameTime(TimeSpan totalGameTime, TimeSpan elapsedGameTime)
	{
		TotalGameTime = totalGameTime;
		ElapsedGameTime = elapsedGameTime;
		IsRunningSlowly = false;
	}
}
