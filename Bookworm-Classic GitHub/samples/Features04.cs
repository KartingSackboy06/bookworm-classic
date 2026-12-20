// v0.4 smoke test: named arguments, 2-D arrays, array initializers, default, property compound assignment,
// nested types, delegates, ref locals, interpolated strings, out var, collection/object initializers.
using System;
using System.Collections.Generic;

namespace Samples
{
    public delegate void Handler(int a, string b);

    public struct Cell
    {
        public int X;
        public int Y;
    }

    public class Holder
    {
        public enum Mode { A, B }

        public struct Inner
        {
            public int V;
        }

        public delegate int Cb(Cell c);

        public Mode mMode = Mode.B;
        public Inner mInner = default;
        public int[] mArr = { 1, 2, 3 };
        public int[,] mGrid = new int[2, 3];
        public int[,] mInit = new int[,] { { 1, 2 }, { 3, 4 } };
        public float[][] mJag = new float[3][];
        public List<int> mList = new List<int> { 1, 2, 3 };
        public Dictionary<int, string> mDict = new Dictionary<int, string> { { 1, "a" } };
        public Handler mH;
        public int Hits;
        float mAlpha;

        public float Alpha
        {
            get { return mAlpha; }
            set { mAlpha = value; }
        }

        public void Draw(int x, bool gray = false, bool dim = false, int z = 7)
        {
            Hits = x + z;
        }

        public void OnEvent(int a, string b)
        {
            Hits = a;
        }

        public void Wire()
        {
            mH = OnEvent;
            mH = new Handler(OnEvent);
            mH(1, "x");
            mH.Invoke(2, "y");
        }

        public void Calls()
        {
            Draw(5, dim: true);
            Draw(x: 1, z: 2);
        }

        public void Props()
        {
            Alpha += 2f;
            Alpha -= 1f;
            Alpha++;
        }

        public int Misc(string s)
        {
            Cell[] cells = new Cell[2];
            ref Cell c = ref cells[1];
            c.Y = 5;
            int n;
            if (!int.TryParse(s, out n))
            {
                return -1;
            }
            string msg = $"hp {n}/{mGrid[1, 2]}";
            mDict.TryGetValue(1, out var found);
            Holder h = new Holder { Hits = 3, Alpha = 0.5f };
            Cell d = default;
            return n + msg.Length + found.Length + h.Hits + d.X + (int)mMode;
        }
    }
}
