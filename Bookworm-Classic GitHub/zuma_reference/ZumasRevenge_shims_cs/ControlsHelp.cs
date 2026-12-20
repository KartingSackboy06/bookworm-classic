using System;
using JeffLib;
using Microsoft.Xna.Framework.Graphics;
using Microsoft.Xna.Framework.Input;
using SexyFramework.Drivers.Graphics;
using SexyFramework.Graphics;
using SexyFramework.Misc;
using SexyFramework.Widget;

namespace ZumasRevenge;

// Vita "Controls" screen: same frame/size/layout as the Help screen (GenericHelp), but each of the six boxes explains one control.
// Opened from the Controls buttons added to the Help, How To Play and main-menu Options screens (GameApp.ShowControlsHelp).
// The left part of every box (where Help draws the power-up icon) is left empty so button images can be added later.
public class ControlsHelp : DialogEx, IDisposable
{
	protected DialogButton mOKBtn;

	protected string[] mHeaders;

	protected string[] mTexts;

	protected ZumaSlideBox mRearToggle;

	public bool mClosing;

	// top / left edge of the Rear Touchpad switch (the notes at the bottom left line up with its top and stop before its left edge)
	private int mToggleTop;

	private int mToggleLeft;

	// the four button icons (Cross, Square, Circle, Triangle) as ONE image, built once from GamePad.ButtonArt (vita_buttonart.cpp)
	private static DeviceImage sIcons;

	public ControlsHelp()
		: base(null, null, 20, isModal: true, "", "", "", 0)
	{
		Font fontByID = Res.GetFontByID(ResID.FONT_SHAGLOUNGE28_GREEN);
		int num = Common._DS(Common._M(1500));
		int num2 = Common._DS(Common._M(1100));
		Resize((GameApp.gApp.mWidth - num) / 2, (GameApp.gApp.mHeight - num2) / 2, num, num2);
		mHasTransparencies = (mHasAlpha = true);
		mClip = false;
		mClosing = false;
		mOKBtn = Common.MakeButton(0, this, TextManager.getInstance().getString(483));
		int num3 = Common._DS(Common._M(304));
		int theHeight = Common._DS(Common._M(162));
		mOKBtn.SetFont(fontByID);
		mOKBtn.Resize((mWidth - num3) / 2, Common._DS(Common._M1(900)), num3, theHeight);
		AddWidget(mOKBtn);
		// four boxes (Shoot | Lily pads, Swap balls | Touchpad toggle); the bottom row holds the notes and the Rear Touchpad switch
		mHeaders = new string[4] { "SHOOT", "LILY PADS", "SWAP BALLS", "TOUCHPAD" };
		mTexts = new string[4]
		{
			"Press Cross or R to shoot, or tap and hold/release to aim/shoot.",
			"Press Square to switch lily pads, or tap the lily pad.",
			"Press Circle or L to switch balls, or tap the frog.",
			""
		};
		// the Options screen's Colorblind Assist switch, with its label replaced
		mRearToggle = new ZumaSlideBox(this, 4, "Rear Touchpad");
		mRearToggle.SetOnOff(GameApp.gApp.mRearTouchEnabled);
		Image imageByID = Res.GetImageByID(ResID.IMAGE_GUI_DIALOG_BOX_MAINMENU_SLIDEBOXBACK);
		mToggleLeft = BoxX(1) + Common._DS(Common._M(650)) - imageByID.GetWidth();
		mToggleTop = BoxY(2) + (Common._DS(Common._M(190)) - imageByID.GetHeight()) / 2;
		mRearToggle.Resize(mToggleLeft, mToggleTop, imageByID.GetWidth(), imageByID.GetHeight());
		AddWidget(mRearToggle);
		if (sIcons == null && GamePad.ButtonArt != null)
		{
			// An image with no render data cannot be drawn (BaseXNARenderDevice.CreateImageRenderData would try to reload it by resource name and crash),
			// so make the GPU texture first and wrap it like a loaded image (the same call the game's own image loader uses).
			XNAGraphicsDriver xNAGraphicsDriver = GameApp.gApp.mGraphicsDriver as XNAGraphicsDriver;
			if (xNAGraphicsDriver != null)
			{
				Texture2D iconTexture = xNAGraphicsDriver.mXNARenderDevice.CreateTexture2D(292, 292, PixelFormat.PixelFormat_A8R8G8B8, renderTarget: false, null, null);
				iconTexture.SetData<uint>(GamePad.ButtonArt);
				sIcons = xNAGraphicsDriver.mXNARenderDevice.GetOptimizedImage(iconTexture, commitBits: false, allowTriReps: false);
			}
		}
		mDrawScale.SetCurve(Common._MP("b+0,2,0.033333,1,####        cY### >P###"));
	}

	public override void Dispose()
	{
		RemoveAllWidgets(doDelete: true, recursive: true);
	}

	// box grid (shared by Draw and the toggle placement); 2 columns x 3 rows, shorter rows than Help to leave room for the footer line
	private int BoxX(int col)
	{
		return Common._DS(Common._M(74)) + col * (Common._DS(Common._M(650)) + Common._DS(Common._M(50)));
	}

	private int BoxY(int row)
	{
		return Common._DS(Common._M(184)) + row * (Common._DS(Common._M(190)) + Common._DS(Common._M(28)));
	}

	// the switch is saved as soon as it changes (checked every frame; ZumaSlideBox does not call back)
	public override void Update()
	{
		base.Update();
		if (mRearToggle != null && mRearToggle.IsOn() != GameApp.gApp.mRearTouchEnabled)
		{
			GameApp.gApp.SetRearTouchEnabled(mRearToggle.IsOn());
		}
	}

	public override void RemoveAllWidgets(bool doDelete, bool recursive)
	{
		base.RemoveAllWidgets(doDelete, recursive);
		mOKBtn = null;
		mRearToggle = null;
	}

	public override void Draw(Graphics g)
	{
		Font fontByID = Res.GetFontByID(ResID.FONT_SHAGEXOTICA68_BASE);
		Font fontByID2 = Res.GetFontByID(ResID.FONT_SHAGLOUNGE28_STROKE);
		Font fontByID3 = Res.GetFontByID(ResID.FONT_SHAGEXOTICA38_BASE);
		Image imageByID = Res.GetImageByID(ResID.IMAGE_GUI_DIALOG_MARQUE_BOX);
		Common.DrawCommonDialogBacking(g, 0, 0, mWidth, mHeight);
		g.SetFont(fontByID);
		g.SetColor(205, 151, 57);
		g.WriteString("CONTROLS", 0, Common._DS(Common._M(130)), mWidth, 0);
		int num5 = Common._DS(Common._M(650));
		int num6 = Common._DS(Common._M(190));
		Rect theRect = new Rect(0, 0, Common._DS(Common._M(500)), 1000);
		for (int i = 0; i < 4; i++)
		{
			int num7 = BoxY(i / 2);
			int num8 = BoxX(i % 2);
			g.PushState();
			g.SetColorizeImages(colorizeImages: true);
			g.SetColor(255, 255, 255, Common._M(160));
			g.DrawImageBox(new Rect(num8, num7, num5, num6), imageByID);
			g.PopState();
			if (sIcons != null)
			{
				// icon cells in the sheet: Shoot = Cross, Lily Pads = Square, Swap Balls = Circle, Touchpad Toggle = Triangle
				int num10 = Common._DS(Common._M(104));
				int num14 = (i % 2) * 146;
				int num15 = (i / 2) * 146;
				g.DrawImage(sIcons, new Rect(num8 + Common._DS(Common._M(14)), num7 + (num6 - num10) / 2, num10, num10), new Rect(num14, num15, 144, 144));
			}
			theRect.mX = num8 + Common._DS(Common._M(126));
			theRect.mY = num7 + Common._DS(Common._M(64));
			theRect.mWidth = Common._DS(Common._M(510));
			g.SetFont(fontByID2);
			g.SetColor(213, 213, 213);
			string text = mTexts[i];
			if (i == 3)
			{
				text = "Press Triangle to assign the rear tap. Current: " + (GameApp.gApp.mRearHop ? "Lily Pad Hop." : "Ball Swap.");
			}
			g.WriteWordWrapped(theRect, text, -1, -1);
			g.SetFont(fontByID3);
			g.SetColor(205, 151, 57);
			g.DrawString(mHeaders[i], theRect.mX + Common._DS(Common._M(0)), num7 + Common._DS(Common._M1(54)));
		}
		// notes on the left of the bottom row, in the header font; the top of LEFT STICK lines up with the top of the Rear Touchpad switch
		g.SetFont(fontByID3);
		g.SetColor(205, 151, 57);
		int num9 = BoxX(0) + Common._DS(Common._M(30));
		int num16 = mToggleTop + fontByID3.GetAscent();
		int num17 = fontByID3.GetHeight() + Common._DS(Common._M(4));
		string text2 = "CIRCLE: back navigation";
		if (num9 + fontByID3.StringWidth(text2) > mToggleLeft - Common._DS(Common._M(24)))
		{
			text2 = "CIRCLE: back";
		}
		g.DrawString("LEFT STICK: aim", num9, num16);
		g.DrawString("START: pause", num9, num16 + num17);
		g.DrawString(text2, num9, num16 + num17 * 2);
	}

	public override void DrawAll(ModalFlags theFlags, Graphics g)
	{
		g.PushState();
		g.Translate(-mX, -mY);
		g.SetColor(0, 0, 0, 130);
		g.FillRect(Common._S(-80), 0, GameApp.gApp.mWidth + Common._S(160), GameApp.gApp.mHeight);
		g.PopState();
		base.DrawAll(theFlags, g);
	}

	public override void ButtonPress(int inButtonID)
	{
		GameApp.gApp.PlaySample(Res.GetSoundByID(ResID.SOUND_BUTTON1));
		base.ButtonPress(inButtonID);
	}

	public override void ButtonDepress(int inButtonID)
	{
		ForceCloseDialog();
	}

	public override void MouseDrag(int x, int y)
	{
	}

	public override void CloseDialog()
	{
		GameApp.gApp.ControlsHelpClosed();
	}

	public void ForceCloseDialog()
	{
		if (mClosing)
		{
			return;
		}
		mClosing = true;
		mDrawScale.SetCurve(Common._MP("b+0,1,0.05,1,~###         ~#A5t"));
		mWidgetFlagsMod.mRemoveFlags |= 16;
	}
}
