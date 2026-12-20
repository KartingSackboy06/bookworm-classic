using System;
using System.Collections.Generic;
using System.Globalization;

namespace Sexy
{
    /// <summary>
    /// Vita port: a tiny XML element tree (elements, attributes; text and comments skipped). Replaces System.Xml.Linq in
    /// ResourceManager, which the C++ runtime does not have. Written with plain loops and Lists so the translator handles it.
    /// </summary>
    public class MiniXElement
    {
        public string mName = "";
        public List<string> mAttrNames = new List<string>();
        public List<string> mAttrValues = new List<string>();
        public List<MiniXElement> mChildren = new List<MiniXElement>();

        public string Attr(string theName, string theDefault)
        {
            for (int i = 0; i < mAttrNames.Count; i++)
            {
                if (mAttrNames[i] == theName)
                {
                    return mAttrValues[i];
                }
            }
            return theDefault;
        }

        public int AttrInt(string theName, int theDefault)
        {
            string aText = Attr(theName, null);
            if (aText == null)
            {
                return theDefault;
            }
            int aValue;
            if (int.TryParse(aText.Trim(), out aValue))
            {
                return aValue;
            }
            return theDefault;
        }

        public double AttrDouble(string theName, double theDefault)
        {
            string aText = Attr(theName, null);
            if (aText == null)
            {
                return theDefault;
            }
            float aValue;
            if (float.TryParse(aText.Trim(), NumberStyles.Float, CultureInfo.InvariantCulture, out aValue))
            {
                return aValue;
            }
            return theDefault;
        }

        /// <summary>The child elements called theName.</summary>
        public List<MiniXElement> Elements(string theName)
        {
            List<MiniXElement> aList = new List<MiniXElement>();
            for (int i = 0; i < mChildren.Count; i++)
            {
                if (mChildren[i].mName == theName)
                {
                    aList.Add(mChildren[i]);
                }
            }
            return aList;
        }
    }

    public static class MiniXml
    {
        /// <summary>Parses theText and returns the root element, or null when it is not well formed enough to read.</summary>
        public static MiniXElement Parse(string theText)
        {
            MiniXElement aRoot = null;
            List<MiniXElement> aStack = new List<MiniXElement>();
            int aPos = 0;
            int aLen = theText.Length;
            while (aPos < aLen)
            {
                int aLt = theText.IndexOf('<', aPos);
                if (aLt < 0)
                {
                    break;
                }
                if (aLt + 3 < aLen && theText[aLt + 1] == '!' && theText[aLt + 2] == '-' && theText[aLt + 3] == '-')
                {
                    int aEnd = theText.IndexOf("-->", aLt + 4);
                    if (aEnd < 0)
                    {
                        return null;
                    }
                    aPos = aEnd + 3;
                    continue;
                }
                if (aLt + 1 < aLen && (theText[aLt + 1] == '?' || theText[aLt + 1] == '!'))
                {
                    int aEnd2 = theText.IndexOf('>', aLt + 1);
                    if (aEnd2 < 0)
                    {
                        return null;
                    }
                    aPos = aEnd2 + 1;
                    continue;
                }
                if (aLt + 1 < aLen && theText[aLt + 1] == '/')
                {
                    int aEnd3 = theText.IndexOf('>', aLt + 2);
                    if (aEnd3 < 0 || aStack.Count == 0)
                    {
                        return null;
                    }
                    aStack.RemoveAt(aStack.Count - 1);
                    aPos = aEnd3 + 1;
                    continue;
                }
                // an opening tag: name, attributes, then '>' or '/>'
                int i = aLt + 1;
                int aNameStart = i;
                while (i < aLen && !IsSpace(theText[i]) && theText[i] != '>' && theText[i] != '/')
                {
                    i++;
                }
                MiniXElement anElement = new MiniXElement();
                anElement.mName = theText.Substring(aNameStart, i - aNameStart);
                bool aSelfClosing = false;
                while (true)
                {
                    while (i < aLen && IsSpace(theText[i]))
                    {
                        i++;
                    }
                    if (i >= aLen)
                    {
                        return null;
                    }
                    if (theText[i] == '>')
                    {
                        i++;
                        break;
                    }
                    if (theText[i] == '/')
                    {
                        aSelfClosing = true;
                        i++;
                        continue;
                    }
                    int aKeyStart = i;
                    while (i < aLen && theText[i] != '=' && !IsSpace(theText[i]) && theText[i] != '>' && theText[i] != '/')
                    {
                        i++;
                    }
                    string aKey = theText.Substring(aKeyStart, i - aKeyStart);
                    while (i < aLen && IsSpace(theText[i]))
                    {
                        i++;
                    }
                    if (i >= aLen || theText[i] != '=')
                    {
                        return null;
                    }
                    i++;
                    while (i < aLen && IsSpace(theText[i]))
                    {
                        i++;
                    }
                    if (i >= aLen || (theText[i] != '"' && theText[i] != '\''))
                    {
                        return null;
                    }
                    char aQuote = theText[i];
                    int aValEnd = theText.IndexOf(aQuote, i + 1);
                    if (aValEnd < 0)
                    {
                        return null;
                    }
                    anElement.mAttrNames.Add(aKey);
                    anElement.mAttrValues.Add(Unescape(theText.Substring(i + 1, aValEnd - i - 1)));
                    i = aValEnd + 1;
                }
                if (aStack.Count > 0)
                {
                    aStack[aStack.Count - 1].mChildren.Add(anElement);
                }
                else if (aRoot == null)
                {
                    aRoot = anElement;
                }
                if (!aSelfClosing)
                {
                    aStack.Add(anElement);
                }
                aPos = i;
            }
            return aRoot;
        }

        private static bool IsSpace(char c)
        {
            return c == ' ' || c == '\t' || c == '\n' || c == '\r';
        }

        private static string Unescape(string theText)
        {
            if (theText.IndexOf('&') < 0)
            {
                return theText;
            }
            string aText = theText.Replace("&lt;", "<");
            aText = aText.Replace("&gt;", ">");
            aText = aText.Replace("&quot;", "\"");
            aText = aText.Replace("&apos;", "'");
            return aText.Replace("&amp;", "&");
        }
    }
}
