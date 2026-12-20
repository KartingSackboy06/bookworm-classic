// xna_shim.h - the hand-written C++ half of the XNA/MonoGame shim (Option A in the Vita layer plan).  v0.1
//
// The translated platform files (BaseXNARenderDevice, XSound*, GameMain, ...) call MonoGame classes. Data-only MonoGame types
// (enums, Viewport, VertexPositionColorTexture, GameTime, touch/gamepad state) are C# in shims_cs/ and translated like any other
// file. Everything here is a class with native state (textures, devices, effects, audio): it is declared in this header and
// implemented in xna_shim.cpp over vitaGL / SceAudio / SceCtrl / SceTouch.
//
// Conventions the translator relies on (an unresolved MonoGame class becomes  Name*  and its members are emitted as plain C# names):
//   * a C# property is a public FIELD here (obj->Width), a C# method is a method (obj->Dispose());
//   * a static property is a static data member (BlendState::AlphaBlend);
//   * a member whose name equals a type name is declared with a leading :: (::GraphicsDevice* GraphicsDevice) so C++ accepts it.
//
// Status: every class compiles; methods that need the Vita backend call XNA_UNIMPLEMENTED(), which logs once.  See the
// "Vita layer plan" project doc, milestones M3-M6, for the order in which they become real.
//
// Include rule (done by the translator): any generated .h/.cpp that mentions one of these names includes this file first.
// It may only include LEAF translated headers (enums, Matrix, Vector*, Rectangle, Color, ...), never a header that includes it back.
#pragma once
#include "cs_runtime.h"
#include "cs_io.h"
#include "xna_fwd.h"
#include "XnaEnums.h"
#include "Viewport.h"
#include "VertexPositionColorTexture.h"
#include "GameTime.h"
#include "XnaInput.h"
#include "XnaTouch.h"
#include "MediaState.h"
#include "SoundState.h"
#include "Matrix.h"
#include "Vector2.h"
#include "Vector3.h"
#include "Vector4.h"
#include "Rectangle.h"
#include "Color.h"
#include <functional>
#include <type_traits>
#include <vector>

void gfx_init();                               // vita_gfx.cpp: vitaGL start-up (once)
void gfx_set_virtual_size(int w, int h);       // the screen size the game's viewport maths uses (GraphicsDeviceManager.Preferred*)
void gfx_log_stats();                          // [gfx] line, called with the [stats] line
void audio_init();                             // vita_audio.cpp: SceAudio port + mixer thread (once)
void audio_update();                           // main thread, once per frame: MediaStateChanged when a song finished
void audio_log_stats();                        // [audio] line, called with the [stats] line
bool bookworm_ime_active();                      // bookworm_native.cpp: the Vita IME dialog is open (renderer services it on swap, input is muted)
unsigned long long gfx_tex_bytes();
int gfx_pending_jobs();                       // vita_gfx.cpp: texture jobs queued by the loader thread, not yet executed by the main thread
void gfx_pump_uploads(int budgetUs);              // vita_gfx.cpp: GPU texture bytes allocated so far (RGBA8)
void xna_pump_frame();                         // xna_shim.cpp: draw + present one frame from inside a long load (throttled, re-entrancy guarded)
void gfx_input_repeat();                       // vita_input.cpp: the 2nd+ Update of one frame: Pressed -> Moved, Released dropped
void gfx_poll_input();                         // vita_input.cpp: fills TouchPanel / GamePad once per frame
void xna_unimplemented(const char* what);   // logs each distinct message once (xna_shim.cpp)
#define XNA_UNIMPLEMENTED() xna_unimplemented(__func__)

using XnaEventHandler = std::function<void(cs::Object*, cs::EventArgs*)>;

struct GraphicsDevice;
struct Game;
struct ContentManager;

// ---------------------------------------------------------------------------------------------------------------- resources
struct GraphicsResource : cs::Object {
    ::GraphicsDevice* GraphicsDevice = nullptr;
    cs::String Name;
    bool IsDisposed = false;
    virtual void Dispose() { IsDisposed = true; }
    virtual ~GraphicsResource() {}
};

struct Texture : GraphicsResource {
    ::SurfaceFormat Format = ::SurfaceFormat::Color;
    int LevelCount = 1;
};

struct TextureCube : Texture { int Size = 0; };
struct Texture3D : Texture { int Width = 0, Height = 0, Depth = 0; };

struct Texture2D : Texture {
    int Width = 0;
    int Height = 0;
    ::Rectangle Bounds;
    uint32_t glTexture = 0;        // vitaGL texture name (0 = not uploaded)
    bool glAllocated = false;      // storage exists (glTexImage2D done), so later SetData calls can use glTexSubImage2D
    uint32_t glMinF = 0, glMagF = 0, glWrapS = 0, glWrapT = 0;   // sampler parameters last set on the GL texture
    // big art sheets (bookworm_texpack.cpp): DXT blocks in a power-of-two texture; draws multiply u,v by uScale,vScale
    float uScale = 1.0f, vScale = 1.0f;
    int potW = 0, potH = 0;        // allocated size of a compressed sheet (0 = ordinary RGBA texture)
    bool packedDxt5 = false;
    uint32_t packedBytes = 0;      // graphics memory a compressed sheet holds
    // takes ownership of `blocks` (malloc'd, covering potW x potH)
    void SetPacked(::GraphicsDevice* gd, int width, int height, int potWidth, int potHeight, bool dxt5, uint8_t* blocks, uint32_t size);
    Texture2D() {}
    Texture2D(::GraphicsDevice* gd, int width, int height);
    Texture2D(::GraphicsDevice* gd, int width, int height, bool mipmap, ::SurfaceFormat format);
    ~Texture2D();
    void Dispose() override;
    static Texture2D* FromStream(::GraphicsDevice* gd, cs::Stream* stream);
    // C# SetData<T>(T[]): pixels in the array's native layout (the game only uses uint = 0xAARRGGBB Sexy pixels)
    template <class T> void SetData(cs::Array<T>* data) { SetDataRaw(data ? (const void*)data->begin() : nullptr, data ? (int)data->Length() * (int)sizeof(T) : 0); }
    template <class T> void GetData(cs::Array<T>* data) { GetDataRaw(data ? (void*)data->begin() : nullptr, data ? (int)data->Length() * (int)sizeof(T) : 0); }
    void SaveAsPng(cs::Stream*, int, int) { XNA_UNIMPLEMENTED(); }
    void SetDataRaw(const void* bytes, int size);
    // M3: a texture read from an .xnb (Color = RGBA8888 bytes, Dxt1/Dxt3/Dxt5 = S3TC blocks). Sets the size/format and, from M5, uploads to vitaGL.
    void SetFromXnb(::SurfaceFormat fmt, int w, int h, const uint8_t* data, uint32_t size);
    void GetDataRaw(void* bytes, int size);
};

struct RenderTarget2D : Texture2D {
    uint32_t glFramebuffer = 0;
    bool Dead = false;   // r18: the GPU could not make this target (out of memory); drawing to it is skipped instead of crashing
    RenderTarget2D(::GraphicsDevice* gd, int width, int height);
    RenderTarget2D(::GraphicsDevice* gd, int width, int height, bool mipmap, ::SurfaceFormat format, int depthFormat);
    void Dispose() override;
};

struct VertexDeclaration : cs::Object {
    int VertexStride = 0;
};
struct IVertexType : cs::Object {};

struct VertexBuffer : GraphicsResource {
    int VertexCount = 0;
    VertexBuffer(::GraphicsDevice* gd, VertexDeclaration* decl, int count, ::BufferUsage usage) { GraphicsDevice = gd; VertexCount = count; }
    template <class T> void SetData(cs::Array<T>*) { XNA_UNIMPLEMENTED(); }
};
struct IndexBuffer : GraphicsResource {
    int IndexCount = 0;
    IndexBuffer(::GraphicsDevice* gd, ::IndexElementSize size, int count, ::BufferUsage usage) { GraphicsDevice = gd; IndexCount = count; }
    template <class T> void SetData(cs::Array<T>*) { XNA_UNIMPLEMENTED(); }
};

// ---------------------------------------------------------------------------------------------------------------- render state
struct BlendState : cs::Object {
    ::Blend AlphaDestinationBlend = ::Blend::Zero;
    ::Blend AlphaSourceBlend = ::Blend::One;
    ::Blend ColorDestinationBlend = ::Blend::Zero;
    ::Blend ColorSourceBlend = ::Blend::One;
    ::BlendFunction AlphaBlendFunction = ::BlendFunction::Add;
    ::BlendFunction ColorBlendFunction = ::BlendFunction::Add;
    cs::String Name;
    static BlendState* Opaque;
    static BlendState* AlphaBlend;        // premultiplied: One, InverseSourceAlpha
    static BlendState* Additive;
    static BlendState* NonPremultiplied;
};

struct SamplerState : cs::Object {
    ::TextureFilter Filter = ::TextureFilter::Linear;
    ::TextureAddressMode AddressU = ::TextureAddressMode::Wrap;
    ::TextureAddressMode AddressV = ::TextureAddressMode::Wrap;
    ::TextureAddressMode AddressW = ::TextureAddressMode::Wrap;
    static SamplerState* LinearClamp;
    static SamplerState* LinearWrap;
    static SamplerState* PointClamp;
    static SamplerState* PointWrap;
};

struct SamplerStateCollection {
    SamplerState* slot[16] = {};
    SamplerState*& operator[](int i) { return slot[i & 15]; }
};

struct DepthStencilState : cs::Object {
    bool DepthBufferEnable = true;
    bool DepthBufferWriteEnable = true;
    ::CompareFunction DepthBufferFunction = ::CompareFunction::LessEqual;
    bool StencilEnable = false;
    ::CompareFunction StencilFunction = ::CompareFunction::Always;
    ::StencilOperation StencilPass = ::StencilOperation::Keep;
    ::StencilOperation StencilFail = ::StencilOperation::Keep;
    ::StencilOperation StencilDepthBufferFail = ::StencilOperation::Keep;
    int ReferenceStencil = 0;
    static DepthStencilState* Default;
    static DepthStencilState* None;
};

struct RasterizerState : cs::Object {
    ::CullMode CullMode = ::CullMode::CullCounterClockwiseFace;
    ::FillMode FillMode = ::FillMode::Solid;
    bool ScissorTestEnable = false;
    static RasterizerState* CullNone;
    static RasterizerState* CullClockwise;
    static RasterizerState* CullCounterClockwise;
};

// ---------------------------------------------------------------------------------------------------------------- device
struct PresentationParameters : cs::Object {
    int BackBufferWidth = 960;
    int BackBufferHeight = 544;
    ::SurfaceFormat BackBufferFormat = ::SurfaceFormat::Color;
    int RenderTargetUsage = 0;
    int PresentationInterval = 0;
    bool IsFullScreen = false;
};
struct GraphicsMetrics : cs::Object { int DrawCount = 0; int PrimitiveCount = 0; int ClearCount = 0; int SpriteCount = 0; int TextureCount = 0; };
struct DisplayMode : cs::Object { int Width = 960; int Height = 544; };
struct GraphicsAdapter : cs::Object {
    ::DisplayMode* CurrentDisplayMode = new ::DisplayMode();
    static ::GraphicsAdapter* DefaultAdapter;
};
struct GraphicsDeviceInformation : cs::Object {
    ::PresentationParameters* PresentationParameters = new ::PresentationParameters();
};
struct PreparingDeviceSettingsEventArgs : cs::EventArgs {
    ::GraphicsDeviceInformation* GraphicsDeviceInformation = new ::GraphicsDeviceInformation();
};
struct ExitingEventArgs : cs::EventArgs {};
struct TextInputEventArgs : cs::EventArgs {
    char16_t Character = 0;
    int Key = 0;
};

struct GraphicsDevice : cs::Object {
    ::PresentationParameters* PresentationParameters = new ::PresentationParameters();
    ::Viewport Viewport;
    ::BlendState* BlendState = nullptr;
    ::DepthStencilState* DepthStencilState = nullptr;
    ::RasterizerState* RasterizerState = nullptr;
    SamplerStateCollection SamplerStates;
    RenderTarget2D* CurrentTarget = nullptr;
    ::GraphicsMetrics* Metrics = new ::GraphicsMetrics();
    ::Rectangle ScissorRectangle;
    template <class T> void GetBackBufferData(cs::Array<T>*) { XNA_UNIMPLEMENTED(); }

    GraphicsDevice();
    void Clear(const ::Color& color);
    void Clear(::ClearOptions options, const ::Color& color, float depth, int stencil);
    void SetRenderTarget(RenderTarget2D* target);
    void Present();

    // The primitive batch the game draws with: T is VertexPositionColorTexture (or VertexPositionColor).
    template <class T>
    void DrawUserPrimitives(::PrimitiveType type, cs::Array<T>* vertices, int vertexOffset, int primitiveCount) {
        DrawUserPrimitivesRaw(type, (const void*)(vertices->begin() + vertexOffset), (int)sizeof(T), VertexKind<T>(), primitiveCount, nullptr, 0);
    }
    template <class T>
    void DrawUserIndexedPrimitives(::PrimitiveType type, cs::Array<T>* vertices, int vertexOffset, int numVertices,
                                   cs::Array<int16_t>* indices, int indexOffset, int primitiveCount) {
        DrawUserPrimitivesRaw(type, (const void*)(vertices->begin() + vertexOffset), (int)sizeof(T), VertexKind<T>(), primitiveCount,
                              indices->begin() + indexOffset, numVertices);
    }
    template <class T> static int VertexKind();   // 0 = position/colour/texture, 1 = position/colour, 2 = position/texture
    void DrawUserPrimitivesRaw(::PrimitiveType type, const void* vertices, int stride, int kind, int primitiveCount, const int16_t* indices, int numVertices);
};
template <> inline int GraphicsDevice::VertexKind<::VertexPositionColorTexture>() { return 0; }
template <> inline int GraphicsDevice::VertexKind<::VertexPositionColor>() { return 1; }
template <> inline int GraphicsDevice::VertexKind<::VertexPositionTexture>() { return 2; }

struct Game;
struct GraphicsDeviceManager : cs::Object {
    ::GraphicsDevice* GraphicsDevice = nullptr;
    bool IsFullScreen = false;
    bool HardwareModeSwitch = true;
    int PreferredBackBufferWidth = 960;
    int PreferredBackBufferHeight = 544;
    bool SynchronizeWithVerticalRetrace = true;
    cs::Event<XnaEventHandler> DeviceCreated;
    cs::Event<std::function<void(cs::Object*, ::PreparingDeviceSettingsEventArgs*)>> PreparingDeviceSettings;
    ::DisplayOrientation SupportedOrientations = ::DisplayOrientation::LandscapeLeft;
    explicit GraphicsDeviceManager(Game* game);
    void ApplyChanges();
};

// ---------------------------------------------------------------------------------------------------------------- effects
struct EffectPass : cs::Object {
    struct XnaEffect* Owner = nullptr;
    void Apply();   // uploads the owner's matrices/texture/state to the GL fixed-function pipeline
};
struct Enumerator;
struct EffectPassCollection : cs::Object {
    std::vector<EffectPass*> items;
    EffectPass* operator[](int i) { return items[i]; }
    EffectPass* Get(int i) { return items[i]; }   // prep patch: 'Passes[0]' on a pointer would index the pointer, not the collection
    Enumerator* GetEnumerator();   // a pointer: the decompiled code declares 'Enumerator e', which the translator spells Enumerator* for an unresolved class
};
// bare name 'Enumerator' is what the decompiled code writes for EffectPassCollection's enumerator
struct Enumerator : cs::Object {
    EffectPassCollection* coll = nullptr;
    int index = -1;
    EffectPass* Current = nullptr;
    bool inUse = false;
    bool MoveNext() { if (!coll || index + 1 >= (int)coll->items.size()) return false; Current = coll->items[++index]; return true; }
    void Dispose();                                   // returns the enumerator to a pool (the game gets one per draw call)
    static Enumerator* Acquire(EffectPassCollection* c);
};
inline Enumerator* EffectPassCollection::GetEnumerator() { return Enumerator::Acquire(this); }
struct EffectTechnique : cs::Object {
    EffectPassCollection* Passes = new EffectPassCollection();
};
// XNA's BasicEffect / AlphaTestEffect start with World = View = Projection = Identity. Bookworm only ever sets View (an orthographic matrix), so a zero default
// collapses every vertex to one point: the r24 log showed all-zero matrices and a black screen.
static inline ::Matrix xna_identity_matrix()
{
    ::Matrix m;
    m.M11 = 1; m.M12 = 0; m.M13 = 0; m.M14 = 0;
    m.M21 = 0; m.M22 = 1; m.M23 = 0; m.M24 = 0;
    m.M31 = 0; m.M32 = 0; m.M33 = 1; m.M34 = 0;
    m.M41 = 0; m.M42 = 0; m.M43 = 0; m.M44 = 1;
    return m;
}
struct XnaEffect : GraphicsResource {
    EffectTechnique* CurrentTechnique = new EffectTechnique();
    XnaEffect() { auto* p = new EffectPass(); p->Owner = this; CurrentTechnique->Passes->items.push_back(p); }
};
struct BasicEffect : XnaEffect {
    ::Matrix Projection = xna_identity_matrix(), View = xna_identity_matrix(), World = xna_identity_matrix();
    bool VertexColorEnabled = false;
    bool TextureEnabled = false;
    Texture2D* Texture = nullptr;
    float Alpha = 1.0f;
    bool LightingEnabled = false;
    bool FogEnabled = false;
    explicit BasicEffect(::GraphicsDevice* gd) { GraphicsDevice = gd; }
};
struct AlphaTestEffect : XnaEffect {
    ::Matrix Projection = xna_identity_matrix(), View = xna_identity_matrix(), World = xna_identity_matrix();
    bool VertexColorEnabled = false;
    Texture2D* Texture = nullptr;
    float Alpha = 1.0f;
    ::CompareFunction AlphaFunction = ::CompareFunction::Greater;
    int ReferenceAlpha = 0;
    explicit AlphaTestEffect(::GraphicsDevice* gd) { GraphicsDevice = gd; }
};

struct SpriteFont : cs::Object {};

struct SpriteBatch : GraphicsResource {
    explicit SpriteBatch(::GraphicsDevice* gd) { GraphicsDevice = gd; }
    // the decompiled calls pass (Nullable)null / (Nullable)rect for the last / third parameter, so those are templates
    // the decompiled code writes (Effect)null, and 'Effect' there is the GAME's Effect class, so the effect parameter is a template too
    template <class F, class N>
    void Begin(::SpriteSortMode sort, BlendState* blend, SamplerState* sampler, DepthStencilState* ds, RasterizerState* rs, F fx, N transform) { BeginRaw(sort, blend); }
    void End() { EndRaw(); }
    void Draw(Texture2D*, const ::Rectangle&, const ::Color&) { XNA_UNIMPLEMENTED(); }
    void Draw(Texture2D*, const ::Vector2&, const ::Color&) { XNA_UNIMPLEMENTED(); }
    template <class N> void Draw(Texture2D*, const ::Rectangle&, N, const ::Color&) { XNA_UNIMPLEMENTED(); }
    void DrawString(SpriteFont*, const cs::String&, const ::Vector2&, const ::Color&) { XNA_UNIMPLEMENTED(); }
    template <class N>
    void Draw(Texture2D* tex, const ::Vector2& position, N sourceRect, const ::Color& color, float rotation, const ::Vector2& origin, float scale, ::SpriteEffects fx, float depth) {
        XNA_UNIMPLEMENTED();
    }
    void BeginRaw(::SpriteSortMode sort, BlendState* blend);
    void EndRaw();
};

// ---------------------------------------------------------------------------------------------------------------- app / content
struct GameWindow : cs::Object {
    ::Rectangle ClientBounds = ::Rectangle(0, 0, 960, 544);
    ::DisplayOrientation CurrentOrientation = ::DisplayOrientation::LandscapeLeft;
    cs::Event<XnaEventHandler> OrientationChanged;
    cs::Event<XnaEventHandler> ClientSizeChanged;
    cs::Event<std::function<void(cs::Object*, ::TextInputEventArgs*)>> TextInput;
    bool AllowUserResizing = false;
};
struct IGameComponent : cs::Object {};
struct GameComponent : IGameComponent {
    ::Game* OwnerGame = nullptr;     // MonoGame calls this member 'Game'; renamed here because a member named like its type breaks derived classes (GamerServicesComponent)
    explicit GameComponent(::Game* g) { OwnerGame = g; }
};
struct GameComponentCollection : cs::List<IGameComponent*> {};

struct ContentManager : cs::Object {
    cs::String RootDirectory;
    cs::IServiceProvider* ServiceProvider = nullptr;
    ContentManager() {}
    explicit ContentManager(cs::IServiceProvider* sp) { ServiceProvider = sp; }
    virtual void Unload() {}
    virtual void Dispose() {}
    // Load<T>(name): implemented per type in xna_content.h (Texture2D*, SoundEffect*, Song*, cs::Array<uint8_t>*, ...)
    // T may be spelled Foo or Foo*; the result is always Foo*
    // Reads <TitleContainer root>/<RootDirectory>/<name>.xnb and returns the object the file holds (Texture2D*, SoundEffect*, XnaSong*,
    // SpriteFont*, cs::Array<uint8_t>*, or whatever the game's own ContentTypeReader returns). Defined in xna_content.cpp. Throws if missing.
    cs::Object* ReadObject(const cs::String& assetName);
    template <class T> std::conditional_t<std::is_pointer<T>::value, T, T*> Load(const cs::String& name)
    {
        using R = std::conditional_t<std::is_pointer<T>::value, T, T*>;
        cs::Object* o = ReadObject(name);
        R r = dynamic_cast<R>(o);
        if (o && !r) cs::Throw("InvalidCastException: content type mismatch");
        return r;
    }
    template <class T> T ReadAsset(const cs::String& name, std::function<void(cs::IDisposable*)>)
    {
        using R = std::conditional_t<std::is_pointer<T>::value, T, T*>;
        return Load<R>(name);
    }
};
// call once from main() before cs_run_static_ctors(): creates Application::Context (assets folder, 960x544 display metrics) and the content root
void xna_platform_init(const char* dataRoot);
const char* xna_data_root();   // e.g. ux0:data/zuma

struct Game : cs::Object {
    ContentManager* Content = nullptr;
    ::GraphicsDevice* GraphicsDevice = nullptr;
    GameWindow* Window = new GameWindow();
    GameComponentCollection* Components = new GameComponentCollection();
    cs::IServiceProvider* Services = nullptr;
    cs::TimeSpan TargetElapsedTime = cs::TimeSpan::FromTicks(166666);
    bool IsFixedTimeStep = true;
    bool IsMouseVisible = false;
    bool IsActive = true;
    Game();
    virtual void Initialize();    // like MonoGame's base: runs LoadContent() once
    virtual void LoadContent() {}
    virtual void UnloadContent() {}
    virtual void Update(::GameTime* gameTime) {}
    virtual void Draw(::GameTime* gameTime) {}
    virtual void OnActivated(cs::Object* sender, cs::EventArgs* args) {}
    virtual void OnDeactivated(cs::Object* sender, cs::EventArgs* args) {}
    virtual void OnExiting(cs::Object* sender, cs::EventArgs* args) {}
    cs::Event<std::function<void(cs::Object*, ::ExitingEventArgs*)>> Exiting;
    cs::Event<XnaEventHandler> Activated;
    cs::Event<XnaEventHandler> Deactivated;
    virtual void Dispose() {}
    void Run();     // the Vita main loop: Initialize, LoadContent, then Update/Draw at 60 Hz until Exit()
    void Exit();
    void PumpFrame();   // see xna_pump_frame()
    bool ExitRequested = false;
    bool contentLoaded = false;
};

// ---------------------------------------------------------------------------------------------------------------- audio
// NOTE: the game declares its own classes named Effect and Song (ZumasRevenge.Effect/Song), so MonoGame's two are XnaEffect / XnaSong here;
// the translator renames the unresolved MonoGame names the same way (Emitter.XnaRenames).
struct XnaSong : cs::Object {
    cs::String Name;
    cs::TimeSpan Duration;
    int handle = -1;         // music backend stream
    void Dispose() {}
    cs::String path;         // file named inside the .xnb (the .mp3 next to it), resolved by the content manager
};
struct MediaQueue : cs::Object {
    XnaSong* ActiveSong = nullptr;
};
struct MediaPlayer {
    static bool GameHasControl;
    static float Volume;
    static bool IsRepeating;
    static ::MediaState State;
    static MediaQueue* Queue;
    static cs::Event<XnaEventHandler> MediaStateChanged;
    static void Play(XnaSong* song);
    static void Stop();
    static void Pause();
    static void Resume();
};

struct SoundEffectInstance : cs::Object {
    float Volume = 1.0f;
    float Pan = 0.0f;
    float Pitch = 0.0f;
    bool IsLooped = false;
    bool IsDisposed = false;   // set by Dispose (XNASoundInstance asks)
    ::SoundState State = ::SoundState::Stopped;
    int voice = -1;
    double pos = 0;          // playback position in source frames (mixer thread)
    bool inList = false;     // is in the mixer's active list
    bool OneShot = false;    // made by SoundEffect::Play and reused for ever: Dispose does not free it
    struct SoundEffect* Effect = nullptr;
    void Play();
    void Stop();
    void Pause();
    void Resume();
    void Dispose();
};
struct SoundEffect : cs::Object {
    cs::String Name;
    cs::TimeSpan Duration;
    std::vector<int16_t> pcm;      // decoded 16-bit PCM (ADPCM is decoded at load time)
    int channels = 1;
    int sampleRate = 44100;
    int loopStart = 0, loopLength = 0;   // in samples
    // Fills pcm/channels/sampleRate from a WAVEFORMATEX blob + data (PCM 16-bit and Microsoft ADPCM); false if the format is unsupported
    bool LoadWave(const uint8_t* fmt, int fmtSize, const uint8_t* data, int dataSize);
    SoundEffectInstance* CreateInstance();
    bool Play() { return Play(1.0f, 0.0f, 0.0f); }
    bool Play(float volume, float pitch, float pan);
    void Dispose();   // frees the decoded audio (vita_audio.cpp); the object stays, so instances that still point at it just fall silent
    static float MasterVolume;
    static SoundEffect* FromStream(cs::Stream* stream);
};

// ---------------------------------------------------------------------------------------------------------------- Android host stand-ins
// GameMain (screen metrics) and WP7ContentManager (asset directory listing) read these; on the Vita Application::Context stays null,
// so GameMain falls back to Window.ClientBounds and WP7ContentManager is replaced by platform/WP7ContentManager.* anyway.
struct DisplayMetrics : cs::Object { int WidthPixels = 960; int HeightPixels = 544; };
struct Resources : cs::Object { ::DisplayMetrics* DisplayMetrics = nullptr; };
struct AssetManager : cs::Object {
    cs::String Root;   // folder that holds 'Content' (ux0:data/zuma on the Vita)
    // names inside Root/path (files and sub-folders); empty for a file or a missing folder, like Android's AssetManager.list
    cs::Array<cs::String>* List(const cs::String& path);
};
struct Context : cs::Object {
    ::Resources* Resources = nullptr;
    ::AssetManager* Assets = nullptr;
};
struct Application {
    static ::Context* Context;
};
