// v0.6 smoke test: nint, discards, user conversion operators, generic classes/methods, interface properties,
// 'new' hiding, typeof(T).IsValueType, Activator.CreateInstance<T>, StringBuilder / string helpers / Enumerable
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;

namespace Smoke06
{
    public interface IThing
    {
        int Size { get; set; }
        int Id { get; }
    }

    public class Wrapper
    {
        public float V;
        public static implicit operator float(Wrapper w) { return w.V; }
        public static explicit operator int(Wrapper w) { return (int)w.V; }
    }

    public class Pool<T>
    {
        private List<T> mItems = new List<T>();
        public static int Created = 0;
        public T Get()
        {
            if (mItems.Count > 0) { T x = mItems[mItems.Count - 1]; mItems.RemoveAt(mItems.Count - 1); return x; }
            Created++;
            return Activator.CreateInstance<T>();
        }
        public void Put(T x) { mItems.Add(x); }
    }

    public class Base { public uint Index() { return 1u; } }
    public class Derived : Base
    {
        public new int Index() { return 2; }
    }

    public static class Util
    {
        public static void Swap<T>(ref T a, ref T b) { T t = a; a = b; b = t; }
        public static bool IsValue<T>() { return typeof(T).IsValueType; }
    }

    public class Features06
    {
        public nint Handle;
        public Wrapper W = new Wrapper();
        public string Run(int n)
        {
            _ = n * 2;
            float f = W;
            int i = (int)W;
            Pool<Wrapper> pool = new Pool<Wrapper>();
            Wrapper w = pool.Get();
            pool.Put(w);
            int a = 1, b = 2;
            Util.Swap(ref a, ref b);
            Derived d = new Derived();
            var sb = new StringBuilder();
            sb.Append("x=").Append(a).Append(' ').Append(f);
            List<int> list = new List<int> { 1, 2, 3 };
            string s = "Hello, World";
            return string.Format("{0}:{1}:{2}:{3}", sb.ToString(), list.Last(), s.Substring(0, 5).ToUpper(), d.Index() + i);
        }
    }
}
