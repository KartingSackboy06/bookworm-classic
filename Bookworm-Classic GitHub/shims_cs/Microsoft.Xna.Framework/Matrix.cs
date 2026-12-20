using System;

namespace Microsoft.Xna.Framework;

// Reference stand-in for MonoGame's Matrix (row-major, row vectors), written so Cs2Cpp can translate it.
public struct Matrix
{
		public float M11;
		public float M12;
		public float M13;
		public float M14;
		public float M21;
		public float M22;
		public float M23;
		public float M24;
		public float M31;
		public float M32;
		public float M33;
		public float M34;
		public float M41;
		public float M42;
		public float M43;
		public float M44;

		public static Matrix Identity = new Matrix(1f, 0f, 0f, 0f, 0f, 1f, 0f, 0f, 0f, 0f, 1f, 0f, 0f, 0f, 0f, 1f);

		public Matrix(float m11, float m12, float m13, float m14, float m21, float m22, float m23, float m24, float m31, float m32, float m33, float m34, float m41, float m42, float m43, float m44)
		{
			M11 = m11;
			M12 = m12;
			M13 = m13;
			M14 = m14;
			M21 = m21;
			M22 = m22;
			M23 = m23;
			M24 = m24;
			M31 = m31;
			M32 = m32;
			M33 = m33;
			M34 = m34;
			M41 = m41;
			M42 = m42;
			M43 = m43;
			M44 = m44;
		}

		public static void Multiply(Matrix a, Matrix b, out Matrix result)
		{
			result = Multiply(a, b);
		}

		public static Matrix Multiply(Matrix a, Matrix b)
		{
			Matrix result = default;
			result.M11 = a.M11 * b.M11 + a.M12 * b.M21 + a.M13 * b.M31 + a.M14 * b.M41;
			result.M12 = a.M11 * b.M12 + a.M12 * b.M22 + a.M13 * b.M32 + a.M14 * b.M42;
			result.M13 = a.M11 * b.M13 + a.M12 * b.M23 + a.M13 * b.M33 + a.M14 * b.M43;
			result.M14 = a.M11 * b.M14 + a.M12 * b.M24 + a.M13 * b.M34 + a.M14 * b.M44;
			result.M21 = a.M21 * b.M11 + a.M22 * b.M21 + a.M23 * b.M31 + a.M24 * b.M41;
			result.M22 = a.M21 * b.M12 + a.M22 * b.M22 + a.M23 * b.M32 + a.M24 * b.M42;
			result.M23 = a.M21 * b.M13 + a.M22 * b.M23 + a.M23 * b.M33 + a.M24 * b.M43;
			result.M24 = a.M21 * b.M14 + a.M22 * b.M24 + a.M23 * b.M34 + a.M24 * b.M44;
			result.M31 = a.M31 * b.M11 + a.M32 * b.M21 + a.M33 * b.M31 + a.M34 * b.M41;
			result.M32 = a.M31 * b.M12 + a.M32 * b.M22 + a.M33 * b.M32 + a.M34 * b.M42;
			result.M33 = a.M31 * b.M13 + a.M32 * b.M23 + a.M33 * b.M33 + a.M34 * b.M43;
			result.M34 = a.M31 * b.M14 + a.M32 * b.M24 + a.M33 * b.M34 + a.M34 * b.M44;
			result.M41 = a.M41 * b.M11 + a.M42 * b.M21 + a.M43 * b.M31 + a.M44 * b.M41;
			result.M42 = a.M41 * b.M12 + a.M42 * b.M22 + a.M43 * b.M32 + a.M44 * b.M42;
			result.M43 = a.M41 * b.M13 + a.M42 * b.M23 + a.M43 * b.M33 + a.M44 * b.M43;
			result.M44 = a.M41 * b.M14 + a.M42 * b.M24 + a.M43 * b.M34 + a.M44 * b.M44;
			return result;
		}

		public static Matrix operator +(Matrix a, Matrix b)
		{
			Matrix r = new Matrix();
			r.M11 = a.M11 + b.M11;
			r.M12 = a.M12 + b.M12;
			r.M13 = a.M13 + b.M13;
			r.M14 = a.M14 + b.M14;
			r.M21 = a.M21 + b.M21;
			r.M22 = a.M22 + b.M22;
			r.M23 = a.M23 + b.M23;
			r.M24 = a.M24 + b.M24;
			r.M31 = a.M31 + b.M31;
			r.M32 = a.M32 + b.M32;
			r.M33 = a.M33 + b.M33;
			r.M34 = a.M34 + b.M34;
			r.M41 = a.M41 + b.M41;
			r.M42 = a.M42 + b.M42;
			r.M43 = a.M43 + b.M43;
			r.M44 = a.M44 + b.M44;
			return r;
		}

		public static Matrix operator -(Matrix a, Matrix b)
		{
			Matrix r = new Matrix();
			r.M11 = a.M11 - b.M11;
			r.M12 = a.M12 - b.M12;
			r.M13 = a.M13 - b.M13;
			r.M14 = a.M14 - b.M14;
			r.M21 = a.M21 - b.M21;
			r.M22 = a.M22 - b.M22;
			r.M23 = a.M23 - b.M23;
			r.M24 = a.M24 - b.M24;
			r.M31 = a.M31 - b.M31;
			r.M32 = a.M32 - b.M32;
			r.M33 = a.M33 - b.M33;
			r.M34 = a.M34 - b.M34;
			r.M41 = a.M41 - b.M41;
			r.M42 = a.M42 - b.M42;
			r.M43 = a.M43 - b.M43;
			r.M44 = a.M44 - b.M44;
			return r;
		}

		public static Matrix operator *(Matrix a, float s)
		{
			Matrix r = new Matrix();
			r.M11 = a.M11 * s;
			r.M12 = a.M12 * s;
			r.M13 = a.M13 * s;
			r.M14 = a.M14 * s;
			r.M21 = a.M21 * s;
			r.M22 = a.M22 * s;
			r.M23 = a.M23 * s;
			r.M24 = a.M24 * s;
			r.M31 = a.M31 * s;
			r.M32 = a.M32 * s;
			r.M33 = a.M33 * s;
			r.M34 = a.M34 * s;
			r.M41 = a.M41 * s;
			r.M42 = a.M42 * s;
			r.M43 = a.M43 * s;
			r.M44 = a.M44 * s;
			return r;
		}

		public static Matrix operator *(float s, Matrix a)
		{
			return a * s;
		}

		public static Matrix operator *(Matrix a, Matrix b)
		{
			return Multiply(a, b);
		}

		public static bool operator ==(Matrix a, Matrix b)
		{
			return a.M11 == b.M11 && a.M12 == b.M12 && a.M13 == b.M13 && a.M14 == b.M14 && a.M21 == b.M21 && a.M22 == b.M22 && a.M23 == b.M23 && a.M24 == b.M24 && a.M31 == b.M31 && a.M32 == b.M32 && a.M33 == b.M33 && a.M34 == b.M34 && a.M41 == b.M41 && a.M42 == b.M42 && a.M43 == b.M43 && a.M44 == b.M44;
		}

		public static bool operator !=(Matrix a, Matrix b)
		{
			return !(a == b);
		}

		public static Matrix CreateTranslation(float x, float y, float z)
		{
			Matrix m = Identity;
			m.M41 = x;
			m.M42 = y;
			m.M43 = z;
			return m;
		}

		public static Matrix CreateScale(float x, float y, float z)
		{
			Matrix m = Identity;
			m.M11 = x;
			m.M22 = y;
			m.M33 = z;
			return m;
		}

		public static Matrix CreateRotationZ(float radians)
		{
			float c = (float)Math.Cos(radians);
			float s = (float)Math.Sin(radians);
			Matrix m = Identity;
			m.M11 = c;
			m.M12 = s;
			m.M21 = 0f - s;
			m.M22 = c;
			return m;
		}

		public static Matrix CreateOrthographicOffCenter(float left, float right, float bottom, float top, float zNearPlane, float zFarPlane)
		{
			Matrix m = Identity;
			m.M11 = 2f / (right - left);
			m.M22 = 2f / (top - bottom);
			m.M33 = 1f / (zNearPlane - zFarPlane);
			m.M41 = (left + right) / (left - right);
			m.M42 = (top + bottom) / (bottom - top);
			m.M43 = zNearPlane / (zNearPlane - zFarPlane);
			return m;
		}

		public static Matrix CreateLookAt(Vector3 cameraPosition, Vector3 cameraTarget, Vector3 cameraUpVector)
		{
			Vector3 zaxis = Vector3.Normalize(cameraPosition - cameraTarget);
			Vector3 xaxis = Vector3.Normalize(Vector3.Cross(cameraUpVector, zaxis));
			Vector3 yaxis = Vector3.Cross(zaxis, xaxis);
			Matrix m = Identity;
			m.M11 = xaxis.X;
			m.M12 = yaxis.X;
			m.M13 = zaxis.X;
			m.M21 = xaxis.Y;
			m.M22 = yaxis.Y;
			m.M23 = zaxis.Y;
			m.M31 = xaxis.Z;
			m.M32 = yaxis.Z;
			m.M33 = zaxis.Z;
			m.M41 = 0f - Vector3.Dot(xaxis, cameraPosition);
			m.M42 = 0f - Vector3.Dot(yaxis, cameraPosition);
			m.M43 = 0f - Vector3.Dot(zaxis, cameraPosition);
			return m;
		}

		public override int GetHashCode()
		{
			return (int)(M11 * 1000f) ^ (int)(M22 * 1000f) ^ (int)(M41 * 1000f) ^ (int)(M42 * 1000f);
		}
}
