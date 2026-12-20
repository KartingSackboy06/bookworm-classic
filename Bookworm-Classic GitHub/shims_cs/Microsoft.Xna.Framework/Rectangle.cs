using System;

namespace Microsoft.Xna.Framework;

// Reference stand-in for MonoGame's Rectangle.
public struct Rectangle
{
		public int X;
		public int Y;
		public int Width;
		public int Height;

		public Rectangle(int x, int y, int width, int height)
		{
			X = x;
			Y = y;
			Width = width;
			Height = height;
		}

		public int Left
		{
			get { return X; }
		}

		public int Right
		{
			get { return X + Width; }
		}

		public int Top
		{
			get { return Y; }
		}

		public int Bottom
		{
			get { return Y + Height; }
		}

		public bool Contains(Point value)
		{
			return value.X >= X && value.X < X + Width && value.Y >= Y && value.Y < Y + Height;
		}

		public void Offset(Point amount)
		{
			X += amount.X;
			Y += amount.Y;
		}

		public static bool operator ==(Rectangle a, Rectangle b)
		{
			return a.X == b.X && a.Y == b.Y && a.Width == b.Width && a.Height == b.Height;
		}

		public static bool operator !=(Rectangle a, Rectangle b)
		{
			return a.X != b.X || a.Y != b.Y || a.Width != b.Width || a.Height != b.Height;
		}

		public override bool Equals(object obj)
		{
			return obj is Rectangle other && this == other;
		}

		public override int GetHashCode()
		{
			return X ^ (Y << 8) ^ (Width << 16) ^ (Height << 24);
		}

		public bool IsEmpty
		{
			get { return Width == 0 && Height == 0 && X == 0 && Y == 0; }
		}

		public void Inflate(int horizontalAmount, int verticalAmount)
		{
			X -= horizontalAmount;
			Y -= verticalAmount;
			Width += horizontalAmount * 2;
			Height += verticalAmount * 2;
		}

		public bool Contains(int x, int y)
		{
			return x >= X && x < X + Width && y >= Y && y < Y + Height;
		}

		public void Offset(int offsetX, int offsetY)
		{
			X += offsetX;
			Y += offsetY;
		}

		public bool Intersects(Rectangle other)
		{
			return other.X < X + Width && X < other.X + other.Width && other.Y < Y + Height && Y < other.Y + other.Height;
		}

		public override string ToString()
		{
			return "{X:" + X + " Y:" + Y + " Width:" + Width + " Height:" + Height + "}";
		}
}
