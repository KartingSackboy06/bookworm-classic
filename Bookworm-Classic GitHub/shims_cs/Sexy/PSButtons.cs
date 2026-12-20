using System;

namespace Sexy
{
    /// <summary>
    /// PlayStation button art for prompts (ported from the Peggle/PS3 PSButtons): "Use {Cross} to select" in a
    /// FancyTextWidget (Lex's balloons) draws the button's icon in the text. Names: {Cross} {Circle} {Square}
    /// {Triangle} {Start} {DPad} {R} {L}. The art is images/help_buttons (8 cells of 40x40: cross, circle, square,
    /// triangle, start, R, L, d-pad); without it the name is printed as plain text.
    /// </summary>
    public static class PSButtons
    {
        private const int SHEET_CELL = 40;

        private static Image sSheet;

        private static bool sTried;

        /// <summary>Loads the sheet once (when first needed); false when it isn't in the assets.</summary>
        public static bool EnsureLoaded()
        {
            if (!sTried)
            {
                sTried = true;
                SexyAppBase anApp = GlobalStaticVars.gSexyAppBase;
                if (anApp != null)
                {
                    sSheet = anApp.GetImage("images/help_buttons", false);
                }
            }
            return sSheet != null;
        }

        public static bool IsLoaded()
        {
            return sSheet != null;
        }

        private static int SheetColumn(string theName)
        {
            if (theName == "Cross")
            {
                return 0;
            }
            if (theName == "Circle")
            {
                return 1;
            }
            if (theName == "Square")
            {
                return 2;
            }
            if (theName == "Triangle")
            {
                return 3;
            }
            if (theName == "Start")
            {
                return 4;
            }
            if (theName == "R")
            {
                return 5;
            }
            if (theName == "L")
            {
                return 6;
            }
            if (theName == "DPad")
            {
                return 7;
            }
            return -1;
        }

        /// <summary>Whether theName is one of the button names (art or not).</summary>
        public static bool IsName(string theName)
        {
            return SheetColumn(theName) >= 0;
        }

        /// <summary>Draws one button centred on (theCenterX, theCenterY), theSize pixels square. False if the art is missing.</summary>
        public static bool DrawButton(Graphics g, string theName, int theCenterX, int theCenterY, int theSize)
        {
            int aColumn = SheetColumn(theName);
            if (aColumn < 0 || !EnsureLoaded())
            {
                return false;
            }
            g.SetColorizeImages(false);
            g.DrawImage(sSheet, new TRect(theCenterX - theSize / 2, theCenterY - theSize / 2, theSize, theSize), new TRect(aColumn * SHEET_CELL, 0, SHEET_CELL, SHEET_CELL));
            return true;
        }
    }
}
