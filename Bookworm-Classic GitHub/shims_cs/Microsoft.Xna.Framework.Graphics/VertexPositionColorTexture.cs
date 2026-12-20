namespace Microsoft.Xna.Framework.Graphics;

// MonoGame vertex types (Color is the Microsoft.Xna.Framework Color stand-in).
// 24 bytes of floats + 4 bytes of colour: the Vita backend converts to its own layout when it draws.
public struct VertexPositionColorTexture
{
	public Vector3 Position;
	public Color Color;
	public Vector2 TextureCoordinate;

	public VertexPositionColorTexture(Vector3 position, Color color, Vector2 textureCoordinate)
	{
		Position = position;
		Color = color;
		TextureCoordinate = textureCoordinate;
	}
}

public struct VertexPositionColor
{
	public Vector3 Position;
	public Color Color;

	public VertexPositionColor(Vector3 position, Color color)
	{
		Position = position;
		Color = color;
	}
}

public struct VertexPositionTexture
{
	public Vector3 Position;
	public Vector2 TextureCoordinate;

	public VertexPositionTexture(Vector3 position, Vector2 textureCoordinate)
	{
		Position = position;
		TextureCoordinate = textureCoordinate;
	}
}
