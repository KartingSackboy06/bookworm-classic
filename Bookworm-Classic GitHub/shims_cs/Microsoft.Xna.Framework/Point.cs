namespace Microsoft.Xna.Framework;

// Stand-in for MonoGame's Point.
public struct Point
{
	public int X;

	public int Y;

	public Point(int x, int y)
	{
		X = x;
		Y = y;
	}

	public static Point Zero
	{
		get { return new Point(0, 0); }
	}

	public static bool operator ==(Point a, Point b)
	{
		return a.X == b.X && a.Y == b.Y;
	}

	public static bool operator !=(Point a, Point b)
	{
		return a.X != b.X || a.Y != b.Y;
	}

	public override int GetHashCode()
	{
		return X * 397 ^ Y;
	}

	public override string ToString()
	{
		return "{X:" + X + " Y:" + Y + "}";
	}
}
