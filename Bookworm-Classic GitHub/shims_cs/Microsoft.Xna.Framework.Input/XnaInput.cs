using System;
using System.Collections.Generic;

namespace Microsoft.Xna.Framework.Input;

public enum ButtonState { Released = 0, Pressed = 1 }

public struct GamePadThumbSticks
{
	public Vector2 Left;
	public Vector2 Right;
	public GamePadThumbSticks(Vector2 left, Vector2 right) { Left = left; Right = right; }
}

public struct GamePadTriggers
{
	public float Left;
	public float Right;
	public GamePadTriggers(float left, float right) { Left = left; Right = right; }
}

public struct GamePadDPad
{
	public ButtonState Up;
	public ButtonState Down;
	public ButtonState Left;
	public ButtonState Right;
	public GamePadDPad(ButtonState up, ButtonState down, ButtonState left, ButtonState right) { Up = up; Down = down; Left = left; Right = right; }
}

public struct GamePadButtons
{
	public ButtonState A;
	public ButtonState B;
	public ButtonState X;
	public ButtonState Y;
	public ButtonState Back;
	public ButtonState Start;
	public ButtonState LeftShoulder;
	public ButtonState RightShoulder;
	public ButtonState LeftStick;
	public ButtonState RightStick;
	public ButtonState BigButton;
	public GamePadButtons(Buttons buttons)
	{
		int b = (int)buttons;
		A = (b & 4096) != 0 ? ButtonState.Pressed : ButtonState.Released;
		B = (b & 8192) != 0 ? ButtonState.Pressed : ButtonState.Released;
		X = (b & 16384) != 0 ? ButtonState.Pressed : ButtonState.Released;
		Y = (b & 32768) != 0 ? ButtonState.Pressed : ButtonState.Released;
		Back = (b & 32) != 0 ? ButtonState.Pressed : ButtonState.Released;
		Start = (b & 16) != 0 ? ButtonState.Pressed : ButtonState.Released;
		LeftShoulder = (b & 256) != 0 ? ButtonState.Pressed : ButtonState.Released;
		RightShoulder = (b & 512) != 0 ? ButtonState.Pressed : ButtonState.Released;
		LeftStick = (b & 64) != 0 ? ButtonState.Pressed : ButtonState.Released;
		RightStick = (b & 128) != 0 ? ButtonState.Pressed : ButtonState.Released;
		BigButton = (b & 2048) != 0 ? ButtonState.Pressed : ButtonState.Released;
	}
}

public struct GamePadState
{
	public bool IsConnected;
	public GamePadButtons Buttons;
	public GamePadDPad DPad;
	public GamePadThumbSticks ThumbSticks;
	public GamePadTriggers Triggers;
	public GamePadState(GamePadThumbSticks thumbSticks, GamePadTriggers triggers, GamePadButtons buttons, GamePadDPad dPad)
	{
		IsConnected = true;
		ThumbSticks = thumbSticks;
		Triggers = triggers;
		Buttons = buttons;
		DPad = dPad;
	}
}

// Filled once per frame by the Vita input code (SceCtrl): GamePad.State.Buttons.Back is the Vita "Select"/back mapping.
public struct GamePadCapabilities
{
	public bool IsConnected;
	public string DisplayName;
}

public struct MouseState
{
	public int X;
	public int Y;
	public ButtonState LeftButton;
	public ButtonState RightButton;
	public ButtonState MiddleButton;
	public int ScrollWheelValue;
	public Point Position
	{
		get { return new Point(X, Y); }
	}
}

// Keys held this frame: the Vita layer fills Mouse/Keyboard (there is no keyboard or mouse; kept so the game's polling code runs unchanged).
public struct KeyboardState
{
	public List<Keys> mDown;
	public bool IsKeyDown(Keys key)
	{
		return mDown != null && mDown.Contains(key);
	}
	public bool IsKeyUp(Keys key)
	{
		return mDown == null || !mDown.Contains(key);
	}
	private static readonly Keys[] sNoKeys = new Keys[0];
	public Keys[] GetPressedKeys()
	{
		if (mDown == null || mDown.Count == 0) return sNoKeys;
		return mDown.ToArray();
	}
}

public static class Mouse
{
	public static MouseState State;
	public static MouseState GetState()
	{
		return State;
	}
}

public static class Keyboard
{
	public static KeyboardState State;
	public static KeyboardState GetState()
	{
		return State;
	}
}

public static class GamePad
{
	public static GamePadCapabilities GetCapabilities(PlayerIndex playerIndex)
	{
		GamePadCapabilities c = default(GamePadCapabilities);
		c.IsConnected = true;
		c.DisplayName = "Vita";
		return c;
	}

	public static GamePadState State;

	// Set every frame by the Vita layer (platform/vita_input.cpp) from the motion sensor, in g; MotionFresh = a new sample is waiting.
	public static double MotionX;
	public static double MotionY;
	public static double MotionZ;
	public static bool MotionFresh;

	// Set once at startup by the Vita layer (platform/vita_user.cpp): the PSN online ID, else the system user name; null = keep the game default.
	public static string UserName;

	// Set once at startup by the Vita layer (platform/vita_buttonart.cpp): 292x292 sheet of ARGB pixels with the Cross/Square/Circle/Triangle icons.
	public static uint[] ButtonArt;

	// Set by the game from the Controls screen: native input only samples the rear touchpad while true.
	public static bool RearEnabled;

	public static GamePadState GetState(PlayerIndex playerIndex)
	{
		return State;
	}
}
