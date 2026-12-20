// Enum stand-ins for MonoGame's Graphics enums. Numeric values match MonoGame (the decompiled game code casts raw ints, e.g. (Blend)3).
using System;

namespace Microsoft.Xna.Framework.Graphics;

public enum Blend { One, Zero, SourceColor, InverseSourceColor, SourceAlpha, InverseSourceAlpha, DestinationColor, InverseDestinationColor, DestinationAlpha, InverseDestinationAlpha, BlendFactor, InverseBlendFactor, SourceAlphaSaturation }
public enum BlendFunction { Add, Subtract, ReverseSubtract, Max, Min }
public enum CompareFunction { Always, Never, Less, LessEqual, Equal, GreaterEqual, Greater, NotEqual }
public enum SurfaceFormat { Color, Bgr565, Bgra5551, Bgra4444, Dxt1, Dxt3, Dxt5, NormalizedByte2, NormalizedByte4, Rgba1010102, Rg32, Rgba64, Alpha8, Single, Vector2, Vector4, HalfSingle, HalfVector2, HalfVector4, HdrBlendable }
public enum PrimitiveType { TriangleList, TriangleStrip, LineList, LineStrip, PointList }
public enum BufferUsage { None, WriteOnly }
public enum StencilOperation { Keep, Zero, Replace, Increment, Decrement, IncrementSaturation, DecrementSaturation, Invert }
public enum IndexElementSize { SixteenBits, ThirtyTwoBits }
public enum CullMode { None, CullClockwiseFace, CullCounterClockwiseFace }
public enum FillMode { Solid, WireFrame }
public enum SpriteEffects { None = 0, FlipHorizontally = 1, FlipVertically = 2 }
public enum SpriteSortMode { Deferred, Immediate, Texture, BackToFront, FrontToBack }
public enum ClearOptions { Target = 1, DepthBuffer = 2, Stencil = 4 }
public enum TextureAddressMode { Wrap, Clamp, Mirror, Border }
public enum TextureFilter { Linear, Point, Anisotropic, LinearMipPoint, PointMipLinear, MinLinearMagPointMipLinear, MinLinearMagPointMipPoint, MinPointMagLinearMipLinear, MinPointMagLinearMipPoint }
