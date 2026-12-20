// v0.5 smoke test: indexer assignment, interpolation formats, foreach over collections, string switch, switch expression, ?. calls
using System;
using System.Collections.Generic;

namespace Smoke05
{
    public class Features05
    {
        public int[] Arr = new int[4];
        public Dictionary<string, int> Map = new Dictionary<string, int>();
        public Action OnDone;

        public string Name(int v)
        {
            switch (v.ToString())
            {
                case "1": return "one";
                case "2": return "two";
                default: return "many";
            }
        }
        public int Kind(string s) => s switch { "a" => 1, "b" => 2, _ => 0 };
        public string Run()
        {
            Arr[1] = 5;
            Map["x"] = 3;
            Map["y"] = 4;
            int total = 0;
            foreach (var kv in Map) total += kv.Value;
            OnDone?.Invoke();
            return $"total={total:D3} f={1.5f:F2} [{Name(2),6}]";
        }
    }
}
