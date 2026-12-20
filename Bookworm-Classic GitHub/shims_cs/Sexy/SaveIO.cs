using System;
using System.Collections.Generic;

namespace Sexy
{
    /// <summary>Port addition: a little byte buffer for the game-in-progress save (no BinaryWriter or reflection in the translated runtime).</summary>
    public class SaveWriter
    {
        private List<byte> mBytes = new List<byte>();

        private byte[] mOut;

        public void Clear()
        {
            mBytes.Clear();
        }

        public void WriteInt(int theValue)
        {
            mBytes.Add((byte)(theValue & 0xff));
            mBytes.Add((byte)((theValue >> 8) & 0xff));
            mBytes.Add((byte)((theValue >> 16) & 0xff));
            mBytes.Add((byte)((theValue >> 24) & 0xff));
        }

        public void WriteBool(bool theValue)
        {
            if (theValue)
            {
                mBytes.Add((byte)1);
            }
            else
            {
                mBytes.Add((byte)0);
            }
        }

        public void WriteDouble(double theValue)
        {
            long aBits = BitConverter.DoubleToInt64Bits(theValue);
            WriteInt((int)(aBits & 0xffffffffL));
            WriteInt((int)((aBits >> 32) & 0xffffffffL));
        }

        public void WriteString(string theValue)
        {
            if (theValue == null)
            {
                theValue = "";
            }
            WriteInt(theValue.Length);
            for (int i = 0; i < theValue.Length; i++)
            {
                WriteInt((int)theValue[i]);
            }
        }

        public void WriteInts(int[] theValues)
        {
            if (theValues == null)
            {
                WriteInt(0);
                return;
            }
            WriteInt(theValues.Length);
            for (int i = 0; i < theValues.Length; i++)
            {
                WriteInt(theValues[i]);
            }
        }

        /// <summary>Writes the whole buffer to thePath.</summary>
        public void Save(string thePath)
        {
            int aCount = mBytes.Count;
            if (mOut == null || mOut.Length != aCount)
            {
                mOut = new byte[aCount];
            }
            for (int i = 0; i < aCount; i++)
            {
                mOut[i] = mBytes[i];
            }
            System.IO.File.WriteAllBytes(thePath, mOut);
        }
    }

    public class SaveReader
    {
        private byte[] mData;

        private int mPos;

        /// <summary>Set when a read went past the end of the file; reads then return 0.</summary>
        public bool mBad;

        public static SaveReader Open(string thePath)
        {
            if (!System.IO.File.Exists(thePath))
            {
                return null;
            }
            SaveReader aReader = new SaveReader();
            aReader.mData = System.IO.File.ReadAllBytes(thePath);
            return aReader;
        }

        public int ReadInt()
        {
            if (mPos + 4 > mData.Length)
            {
                mBad = true;
                return 0;
            }
            int aValue = (int)mData[mPos] | ((int)mData[mPos + 1] << 8) | ((int)mData[mPos + 2] << 16) | ((int)mData[mPos + 3] << 24);
            mPos += 4;
            return aValue;
        }

        public bool ReadBool()
        {
            if (mPos + 1 > mData.Length)
            {
                mBad = true;
                return false;
            }
            mPos++;
            return mData[mPos - 1] != 0;
        }

        public double ReadDouble()
        {
            long aLow = (long)ReadInt() & 0xffffffffL;
            long aHigh = (long)ReadInt() & 0xffffffffL;
            return BitConverter.Int64BitsToDouble(aLow | (aHigh << 32));
        }

        public string ReadString()
        {
            int aLength = ReadInt();
            if (aLength < 0 || aLength > 100000 || mBad)
            {
                mBad = true;
                return "";
            }
            char[] aChars = new char[aLength];
            for (int i = 0; i < aLength; i++)
            {
                aChars[i] = (char)ReadInt();
            }
            return new string(aChars);
        }

        /// <summary>Reads an int array into theOld when it has one (same length kept), else returns a new array.</summary>
        public int[] ReadIntsInto(int[] theOld)
        {
            int aLength = ReadInt();
            if (aLength < 0 || aLength > 100000 || mBad)
            {
                mBad = true;
                return theOld;
            }
            int[] aValues = new int[aLength];
            for (int i = 0; i < aLength; i++)
            {
                aValues[i] = ReadInt();
            }
            if (theOld == null)
            {
                return aValues;
            }
            for (int i = 0; i < aLength && i < theOld.Length; i++)
            {
                theOld[i] = aValues[i];
            }
            return theOld;
        }
    }
}
