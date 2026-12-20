// v0.7 smoke test: primary constructors, nested-type access to outer statics, comparers, object[] boxing,
// compound assignment with user operators, float %, const inlining, struct -> interface boxing
using System;
using System.Collections.Generic;

namespace Smoke07
{
    public struct Pair(int a, float b)
    {
        public int A = a;
        public float B = b;
        public static Pair Default = new Pair(-1, b: 1f, a: 2);
    }

    public interface IShape { float Area { get; } }
    public struct Square : IShape
    {
        public float S;
        public float Area { get { return S * S; } }
    }

    public struct V
    {
        public float X;
        public static V operator +(V p, V q) { V r; r.X = p.X + q.X; return r; }
    }

    public class SortDesc : Comparer<int>
    {
        public override int Compare(int x, int y) { return y.CompareTo(x); }
    }

    public class Outer
    {
        public const int N = 4;
        public static int Count = 8;
        public class Inner
        {
            public float[] Table = new float[Count];
            public int Twice() { return Count * 2 + N; }
        }
        public Inner I;
    }

    public class Features07
    {
        public static float Show(IShape s) { return s.Area; }
        public string Run()
        {
            Pair p = Pair.Default;
            Square sq = new Square(); sq.S = 3f;
            V v = new V(); V w = new V(); v += w;
            float m = 7.5f % 2f;
            m %= 2f;
            List<int> l = new List<int> { 3, 1, 2 };
            l.Sort(new SortDesc());
            string s = string.Concat(new object[3] { "a", 5, 1.5f });
            return s + Show(sq) + m + l[0] + p.A + Outer.N;
        }
    }
}
