// v0.3 smoke test: the constructs that blocked Rect/FRect/DRect/Point in v0.2 (is, as, is-pattern, ?., ??, struct boxing).
using System;

namespace Samples
{
    public class Node
    {
        public int mV;
        public Node mNext;

        public override bool Equals(object obj)
        {
            Node n = obj as Node;
            return n != null && n.mV == mV;
        }

        public override int GetHashCode()
        {
            return base.GetHashCode();
        }

        public int NextV()
        {
            return mNext?.mV ?? -1;
        }

        public void Touch()
        {
            mNext?.Touch();
        }

        public static bool operator ==(Node a, Node b)
        {
            return a?.Equals(b) ?? ((object)b == null);
        }

        public static bool operator !=(Node a, Node b)
        {
            return !(a == b);
        }
    }

    public struct Pair
    {
        public int A;
        public int B;

        public Pair(int a, int b)
        {
            A = a;
            B = b;
        }

        public Pair(Pair p)
        {
            A = p.A;
            B = p.B;
        }

        public override bool Equals(object obj)
        {
            if (obj != null && obj is Pair q)
            {
                return q.A == A && q.B == B;
            }
            return false;
        }

        public override int GetHashCode()
        {
            return base.GetHashCode();
        }

        public Pair Self()
        {
            return this;
        }

        public void Set(ref int a, ref int b)
        {
            A = a;
            B = b;
        }

        public void Set(int a, int b)
        {
            A = a;
            B = b;
        }

        public static bool operator ==(Pair x, Pair y)
        {
            if ((object)x == null)
            {
                return (object)y == null;
            }
            return x.Equals(y);
        }

        public static bool operator !=(Pair x, Pair y)
        {
            return !(x == y);
        }
    }

    public class Checker
    {
        public bool IsNode(object o) { return o is Node; }
        public bool IsNotNull(Node n) { return n is not null; }
        public bool NullTest(Node n) { return (object)n == null; }
    }
}
