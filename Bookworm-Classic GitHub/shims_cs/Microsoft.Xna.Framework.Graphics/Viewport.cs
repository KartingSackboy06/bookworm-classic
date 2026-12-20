namespace Microsoft.Xna.Framework.Graphics;

public struct Viewport
{
	public int X;
	public int Y;
	public int Width;
	public int Height;
	public float MinDepth;
	public float MaxDepth;

	public Viewport(int x, int y, int width, int height)
	{
		X = x;
		Y = y;
		Width = width;
		Height = height;
		MinDepth = 0f;
		MaxDepth = 1f;
	}
}
