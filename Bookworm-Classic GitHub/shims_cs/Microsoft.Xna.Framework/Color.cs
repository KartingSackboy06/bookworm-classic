using System;

namespace Microsoft.Xna.Framework;

// Stand-in for MonoGame's Color (R, G, B, A bytes; premultiplied by the game where needed). Written so Cs2Cpp can translate it.
public struct Color
{
	public byte R;

	public byte G;

	public byte B;

	public byte A;

	public Color(int r, int g, int b)
	{
		R = ClampToByte(r);
		G = ClampToByte(g);
		B = ClampToByte(b);
		A = 255;
	}

	public Color(int r, int g, int b, int alpha)
	{
		R = ClampToByte(r);
		G = ClampToByte(g);
		B = ClampToByte(b);
		A = ClampToByte(alpha);
	}

	public Color(byte r, byte g, byte b, byte alpha)
	{
		R = r;
		G = g;
		B = b;
		A = alpha;
	}

	public Color(uint packedValue)
	{
		R = (byte)(packedValue & 0xFF);
		G = (byte)((packedValue >> 8) & 0xFF);
		B = (byte)((packedValue >> 16) & 0xFF);
		A = (byte)((packedValue >> 24) & 0xFF);
	}

	private static byte ClampToByte(int v)
	{
		if (v < 0)
		{
			return 0;
		}
		if (v > 255)
		{
			return 255;
		}
		return (byte)v;
	}

	// ABGR packed, as in MonoGame
	public uint PackedValue
	{
		get
		{
			return ((uint)A << 24) | ((uint)B << 16) | ((uint)G << 8) | (uint)R;
		}
		set
		{
			R = (byte)(value & 0xFF);
			G = (byte)((value >> 8) & 0xFF);
			B = (byte)((value >> 16) & 0xFF);
			A = (byte)((value >> 24) & 0xFF);
		}
	}

	public static Color White
	{
		get { return new Color(255, 255, 255, 255); }
	}

	public static Color Black
	{
		get { return new Color(0, 0, 0, 255); }
	}

	public static Color Transparent
	{
		get { return new Color(0, 0, 0, 0); }
	}

	public static Color Multiply(Color value, float scale)
	{
		return new Color((int)((float)(int)value.R * scale), (int)((float)(int)value.G * scale), (int)((float)(int)value.B * scale), (int)((float)(int)value.A * scale));
	}

	public static Color operator *(Color value, float scale)
	{
		return Multiply(value, scale);
	}

	public static bool operator ==(Color a, Color b)
	{
		return a.R == b.R && a.G == b.G && a.B == b.B && a.A == b.A;
	}

	public static bool operator !=(Color a, Color b)
	{
		return !(a.R == b.R && a.G == b.G && a.B == b.B && a.A == b.A);
	}

	public override int GetHashCode()
	{
		return R | (G << 8) | (B << 16) | (A << 24);
	}

	public override string ToString()
	{
		return "{R:" + R + " G:" + G + " B:" + B + " A:" + A + "}";
	}

	public static Color Lerp(Color a, Color b, float amount)
	{
		if (amount < 0f) amount = 0f;
		if (amount > 1f) amount = 1f;
		return new Color((int)(a.R + (b.R - a.R) * amount), (int)(a.G + (b.G - a.G) * amount), (int)(a.B + (b.B - a.B) * amount), (int)(a.A + (b.A - a.A) * amount));
	}
}
