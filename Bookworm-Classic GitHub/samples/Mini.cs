// Smoke-test input for Cs2Cpp. Covers the constructs earlier review found broken (class ==, flag enums, override
// on ToString/Equals, base calls, null strings, bool containers, try/catch/finally, static constructors,
// mixed Math types, = new Foo() initializers) plus one lambda that MUST come out as CS_TODO_*.
using System;
using System.Collections.Generic;

namespace Smoke
{
    [Flags]
    public enum Kind { None = 0, Red = 1, Blue = 4 }

    public struct Pt
    {
        public float X;
        public float Y;
        public Pt(float x, float y) { X = x; Y = y; }
        public static Pt operator +(Pt a, Pt b) { return new Pt(a.X + b.X, a.Y + b.Y); }
        public float Length() { return (float)Math.Sqrt(X * X + Y * Y); }
        public override string ToString() { return "pt"; }
    }

    public class Part
    {
        public int N = 3;
    }

    public class Base
    {
        public int Id = 1;
        public virtual int Score() { return Id; }
        public override string ToString() { return "Base"; }
        public override int GetHashCode() { return Id; }
        public override bool Equals(object obj) { return this == (Base)obj; }
        public static bool operator ==(Base a, Base b) { return a.Id == b.Id; }
        public static bool operator !=(Base a, Base b) { return a.Id != b.Id; }
    }

    public class Thing : Base
    {
        public static int Count;
        public Part P = new Part();
        public List<bool> Flags = new List<bool>();
        public bool[] Seen = new bool[4];
        public List<int> Items = new List<int>();
        public Dictionary<string, int> Lookup = new Dictionary<string, int>();
        public string Name = null;
        public Kind Color { get; set; }
        public int Doubled { get { return Id * 2; } }

        static Thing() { Count = 100; }

        public Thing(int id) { Id = id; Count++; }

        public override int Score()
        {
            int total = base.Score() + Doubled;
            for (int i = 0; i < Items.Count; i++) total += Items[i];
            foreach (int v in Items) total += v;
            switch (Color)
            {
                case Kind.Red: total += 10; break;
                case Kind.Blue: total += 20; break;
                default: break;
            }
            return total;
        }

        public bool HasRed(Kind k) { return (k & Kind.Red) != 0; }
        public Kind WithoutRed(Kind k) { return k & ~Kind.Red; }
        public bool Same(Base a, Base b) { return a == b; }
        public bool NoName() { return Name == null; }
        public float Mixed() { return (float)Math.Sin(1.0f) + Math.Max(2, 3.5f); }
        public string Describe() { return "thing " + Id + ": " + Score(); }

        public int Risky(int i)
        {
            int r = 0;
            try
            {
                if (i < 0) throw new Exception("neg");
                r = i;
            }
            catch (Exception)
            {
                r = -1;
            }
            finally
            {
                r += 1000;
            }
            return r;
        }

        public int WithLambda()
        {
            Func<int, int> f = x => x + 1;
            return f(Id);
        }
    }
}
