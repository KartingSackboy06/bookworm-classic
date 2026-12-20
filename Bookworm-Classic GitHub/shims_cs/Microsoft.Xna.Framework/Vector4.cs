using System;

namespace Microsoft.Xna.Framework;

// Reference stand-in for MonoGame's Vector4 (Color.ToVector4 / Vector4.Lerp are the only uses in the game).
public struct Vector4
{
		public float X;
		public float Y;
		public float Z;
		public float W;

		public Vector4(float x, float y, float z, float w)
		{
			X = x;
			Y = y;
			Z = z;
			W = w;
		}

		public static Vector4 Lerp(Vector4 a, Vector4 b, float amount)
		{
			return new Vector4(a.X + (b.X - a.X) * amount, a.Y + (b.Y - a.Y) * amount, a.Z + (b.Z - a.Z) * amount, a.W + (b.W - a.W) * amount);
		}
}
