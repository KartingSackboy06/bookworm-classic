using System;

namespace Microsoft.Xna.Framework;

// Reference stand-in for MonoGame's MathHelper.
public static class MathHelper
{
		public const float Pi = 3.14159274f;
		public const float PiOver2 = 1.57079637f;
		public const float TwoPi = 6.28318548f;

		public static float Min(float value1, float value2)
		{
			return (value1 < value2) ? value1 : value2;
		}

		public static float Max(float value1, float value2)
		{
			return (value1 > value2) ? value1 : value2;
		}

		public static float ToRadians(float degrees)
		{
			return degrees * 0.0174532924f;
		}

		public static float ToDegrees(float radians)
		{
			return radians * 57.2957764f;
		}

		public static float Clamp(float value, float min, float max)
		{
			if (value < min)
			{
				return min;
			}
			if (value > max)
			{
				return max;
			}
			return value;
		}

		public static float Lerp(float a, float b, float amount)
		{
			return a + (b - a) * amount;
		}
}
