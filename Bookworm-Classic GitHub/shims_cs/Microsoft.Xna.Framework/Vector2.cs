using System;

namespace Microsoft.Xna.Framework;

// Reference stand-in for MonoGame's Vector2, written so Cs2Cpp can translate it.
public struct Vector2
{
		public float X;
		public float Y;

		public static Vector2 Zero = new Vector2(0f, 0f);
		public static Vector2 One = new Vector2(1f, 1f);
		public static Vector2 UnitX = new Vector2(1f, 0f);
		public static Vector2 UnitY = new Vector2(0f, 1f);

		public Vector2(float x, float y)
		{
			X = x;
			Y = y;
		}

		public Vector2(float value)
		{
			X = value;
			Y = value;
		}

		public float Length()
		{
			return (float)Math.Sqrt((double)(X * X + Y * Y));
		}

		public float LengthSquared()
		{
			return X * X + Y * Y;
		}

		public void Normalize()
		{
			float len = (float)Math.Sqrt((double)(X * X + Y * Y));
			float inv = 1f / len;
			X *= inv;
			Y *= inv;
		}

		public static Vector2 Normalize(Vector2 value)
		{
			float len = (float)Math.Sqrt((double)(value.X * value.X + value.Y * value.Y));
			float inv = 1f / len;
			return new Vector2(value.X * inv, value.Y * inv);
		}

		public static float Dot(Vector2 a, Vector2 b)
		{
			return a.X * b.X + a.Y * b.Y;
		}

		public static float Distance(Vector2 a, Vector2 b)
		{
			float dx = a.X - b.X;
			float dy = a.Y - b.Y;
			return (float)Math.Sqrt((double)(dx * dx + dy * dy));
		}

		public static float DistanceSquared(Vector2 a, Vector2 b)
		{
			float dx = a.X - b.X;
			float dy = a.Y - b.Y;
			return dx * dx + dy * dy;
		}

		public static Vector2 Lerp(Vector2 a, Vector2 b, float amount)
		{
			return new Vector2(a.X + (b.X - a.X) * amount, a.Y + (b.Y - a.Y) * amount);
		}

		public static Vector2 Min(Vector2 a, Vector2 b)
		{
			return new Vector2(Math.Min(a.X, b.X), Math.Min(a.Y, b.Y));
		}

		public static Vector2 Max(Vector2 a, Vector2 b)
		{
			return new Vector2(Math.Max(a.X, b.X), Math.Max(a.Y, b.Y));
		}

		public static void Transform(Vector2 position, Matrix matrix, out Vector2 result)
		{
			result = Transform(position, matrix);
		}

		public static Vector2 Transform(Vector2 position, Matrix matrix)
		{
			return new Vector2(position.X * matrix.M11 + position.Y * matrix.M21 + matrix.M41, position.X * matrix.M12 + position.Y * matrix.M22 + matrix.M42);
		}

		public static Vector2 operator +(Vector2 a, Vector2 b)
		{
			return new Vector2(a.X + b.X, a.Y + b.Y);
		}

		public static Vector2 operator -(Vector2 a, Vector2 b)
		{
			return new Vector2(a.X - b.X, a.Y - b.Y);
		}

		public static Vector2 operator -(Vector2 a)
		{
			return new Vector2(0f - a.X, 0f - a.Y);
		}

		public static Vector2 operator *(Vector2 a, Vector2 b)
		{
			return new Vector2(a.X * b.X, a.Y * b.Y);
		}

		public static Vector2 operator *(Vector2 a, float s)
		{
			return new Vector2(a.X * s, a.Y * s);
		}

		public static Vector2 operator *(float s, Vector2 a)
		{
			return new Vector2(a.X * s, a.Y * s);
		}

		public static Vector2 operator /(Vector2 a, float s)
		{
			float inv = 1f / s;
			return new Vector2(a.X * inv, a.Y * inv);
		}

		public static bool operator ==(Vector2 a, Vector2 b)
		{
			return a.X == b.X && a.Y == b.Y;
		}

		public static bool operator !=(Vector2 a, Vector2 b)
		{
			return a.X != b.X || a.Y != b.Y;
		}

		public override bool Equals(object obj)
		{
			return obj is Vector2 other && X == other.X && Y == other.Y;
		}

		public override int GetHashCode()
		{
			return base.GetHashCode();
		}

		public override string ToString()
		{
			return "{X:" + X + " Y:" + Y + "}";
		}
}
