using System;
using System.Collections.Generic;

namespace Microsoft.Xna.Framework.Input.Touch;

// Same numeric values the game's decompiled code compares against (Pressed = 2, Moved = 1, Released = 3).
public enum TouchLocationState { Invalid = 0, Moved = 1, Pressed = 2, Released = 3 }

public struct TouchLocation
{
	public int Id;
	public Vector2 Position;
	public TouchLocationState State;
	public bool HasPrev;
	public Vector2 PrevPosition;
	public TouchLocationState PrevState;

	public TouchLocation(int id, TouchLocationState state, Vector2 position)
	{
		Id = id;
		State = state;
		Position = position;
		HasPrev = false;
		PrevPosition = Vector2.Zero;
		PrevState = TouchLocationState.Invalid;
	}

	public bool TryGetPreviousLocation(ref TouchLocation previous)
	{
		if (!HasPrev)
		{
			return false;
		}
		previous = new TouchLocation(Id, PrevState, PrevPosition);
		return true;
	}
}

public struct TouchPanelCapabilities
{
	public bool IsConnected;
	public int MaximumTouchCount;
}

public struct TouchEnumerator
{
	private List<TouchLocation> mList;
	private int mIndex;
	private TouchLocation mCurrent;

	public TouchEnumerator(List<TouchLocation> list)
	{
		mList = list;
		mIndex = -1;
		mCurrent = default(TouchLocation);
	}

	public TouchLocation Current
	{
		get { return mCurrent; }
	}

	public bool MoveNext()
	{
		mIndex++;
		if (mList == null || mIndex >= mList.Count)
		{
			return false;
		}
		mCurrent = mList[mIndex];
		return true;
	}

	public void Dispose()
	{
	}
}

public struct TouchCollection
{
	public List<TouchLocation> mItems;

	public int Count
	{
		get { return mItems == null ? 0 : mItems.Count; }
	}

	public TouchEnumerator GetEnumerator()
	{
		return new TouchEnumerator(mItems);
	}
}

// Filled once per frame by the Vita input code (SceTouch front panel): Current holds the touches of this frame.
public static class TouchPanel
{
	public static int DisplayWidth = 960;
	public static int DisplayHeight = 544;
	public static List<TouchLocation> Current = new List<TouchLocation>();

	public static TouchPanelCapabilities GetCapabilities()
	{
		TouchPanelCapabilities c = default(TouchPanelCapabilities);
		c.IsConnected = true;
		c.MaximumTouchCount = 6;
		return c;
	}

	public static TouchCollection GetState()
	{
		TouchCollection c = default(TouchCollection);
		c.mItems = Current;
		return c;
	}
}
