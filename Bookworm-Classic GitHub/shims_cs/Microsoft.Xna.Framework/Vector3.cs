using System;

namespace Microsoft.Xna.Framework;

// Reference stand-in for MonoGame's Vector3, written so Cs2Cpp can translate it.
public struct Vector3
{
		public float X;
		public float Y;
		public float Z;

		public static Vector3 Zero = new Vector3(0f, 0f, 0f);
		public static Vector3 One = new Vector3(1f, 1f, 1f);
		public static Vector3 Up = new Vector3(0f, 1f, 0f);

		public Vector3(float x, float y, float z)
		{
			X = x;
			Y = y;
			Z = z;
		}

		public Vector3(Vector2 xy, float z)
		{
			X = xy.X;
			Y = xy.Y;
			Z = z;
		}

		public static Vector3 Multiply(Vector3 a, Vector3 b)
		{
			return new Vector3(a.X * b.X, a.Y * b.Y, a.Z * b.Z);
		}

		public static Vector3 Divide(Vector3 a, Vector3 b)
		{
			return new Vector3(a.X / b.X, a.Y / b.Y, a.Z / b.Z);
		}

		public Vector3(float value)
		{
			X = value;
			Y = value;
			Z = value;
		}

		public float Length()
		{
			return (float)Math.Sqrt((double)(X * X + Y * Y + Z * Z));
		}

		public float LengthSquared()
		{
			return X * X + Y * Y + Z * Z;
		}

		public void Normalize()
		{
			float inv = 1f / (float)Math.Sqrt((double)(X * X + Y * Y + Z * Z));
			X *= inv;
			Y *= inv;
			Z *= inv;
		}

		public static Vector3 Normalize(Vector3 value)
		{
			float inv = 1f / (float)Math.Sqrt((double)(value.X * value.X + value.Y * value.Y + value.Z * value.Z));
			return new Vector3(value.X * inv, value.Y * inv, value.Z * inv);
		}

		public static float Dot(Vector3 a, Vector3 b)
		{
			return a.X * b.X + a.Y * b.Y + a.Z * b.Z;
		}

		public static void Cross(Vector3 a, Vector3 b, out Vector3 result)
		{
			result = Cross(a, b);
		}

		public static Vector3 Cross(Vector3 a, Vector3 b)
		{
			return new Vector3(a.Y * b.Z - a.Z * b.Y, a.Z * b.X - a.X * b.Z, a.X * b.Y - a.Y * b.X);
		}

		public static Vector3 Multiply(Vector3 a, float s)
		{
			return new Vector3(a.X * s, a.Y * s, a.Z * s);
		}

		public static Vector3 Divide(Vector3 a, float s)
		{
			float inv = 1f / s;
			return new Vector3(a.X * inv, a.Y * inv, a.Z * inv);
		}

		public static Vector3 Lerp(Vector3 a, Vector3 b, float amount)
		{
			return new Vector3(a.X + (b.X - a.X) * amount, a.Y + (b.Y - a.Y) * amount, a.Z + (b.Z - a.Z) * amount);
		}

		public static Vector3 Transform(Vector3 position, Matrix matrix)
		{
			return new Vector3(position.X * matrix.M11 + position.Y * matrix.M21 + position.Z * matrix.M31 + matrix.M41, position.X * matrix.M12 + position.Y * matrix.M22 + position.Z * matrix.M32 + matrix.M42, position.X * matrix.M13 + position.Y * matrix.M23 + position.Z * matrix.M33 + matrix.M43);
		}

		public static void Transform(Vector3 position, Matrix matrix, out Vector3 result)
		{
			result = Transform(position, matrix);
		}

		public static Vector3 operator +(Vector3 a, Vector3 b)
		{
			return new Vector3(a.X + b.X, a.Y + b.Y, a.Z + b.Z);
		}

		public static Vector3 operator -(Vector3 a, Vector3 b)
		{
			return new Vector3(a.X - b.X, a.Y - b.Y, a.Z - b.Z);
		}

		public static Vector3 operator -(Vector3 a)
		{
			return new Vector3(0f - a.X, 0f - a.Y, 0f - a.Z);
		}

		public static Vector3 operator *(Vector3 a, float s)
		{
			return new Vector3(a.X * s, a.Y * s, a.Z * s);
		}

		public static Vector3 operator *(float s, Vector3 a)
		{
			return new Vector3(a.X * s, a.Y * s, a.Z * s);
		}

		public static Vector3 operator /(Vector3 a, float s)
		{
			float inv = 1f / s;
			return new Vector3(a.X * inv, a.Y * inv, a.Z * inv);
		}

		public static bool operator ==(Vector3 a, Vector3 b)
		{
			return a.X == b.X && a.Y == b.Y && a.Z == b.Z;
		}

		public static bool operator !=(Vector3 a, Vector3 b)
		{
			return a.X != b.X || a.Y != b.Y || a.Z != b.Z;
		}

		public override bool Equals(object obj)
		{
			return obj is Vector3 other && X == other.X && Y == other.Y && Z == other.Z;
		}

		public override int GetHashCode()
		{
			return base.GetHashCode();
		}

		public override string ToString()
		{
			return "{X:" + X + " Y:" + Y + " Z:" + Z + "}";
		}
}
