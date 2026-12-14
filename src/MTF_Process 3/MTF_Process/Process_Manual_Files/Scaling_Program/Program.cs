using System;
using System.IO;
using System.Linq;
using System.Drawing;
using System.Drawing.Imaging;
using System.Drawing.Drawing2D;
using System.Runtime.InteropServices;

namespace Scaling_Program
{
    internal class Program
    {
        // Target size
        private const int TargetWidth = 280;
        private const int TargetHeight = 248;

        static void Main(string[] args)
        {
            string inputFolder = args.Length > 0 ? args[0] : PromptForFolder();
            if (string.IsNullOrWhiteSpace(inputFolder) || !Directory.Exists(inputFolder))
            {
                Console.WriteLine("Folder not found.");
                return;
            }

            string outputFolder = Path.Combine(inputFolder, "converted_280x248_preserveformat");
            Directory.CreateDirectory(outputFolder);

            string[] extensions = new[] { ".bmp", ".png", ".jpg", ".jpeg", ".tif", ".tiff" };
            var files = Directory.GetFiles(inputFolder)
                        .Where(f => extensions.Contains(Path.GetExtension(f).ToLowerInvariant()))
                        .ToArray();

            if (files.Length == 0)
            {
                Console.WriteLine("No image files found.");
                return;
            }

            foreach (var file in files)
            {
                try
                {
                    using (var src = new Bitmap(file))
                    {
                        // Draw scaled image to a high-quality temporary 24bpp bitmap
                        using (var tmp = new Bitmap(TargetWidth, TargetHeight, PixelFormat.Format24bppRgb))
                        using (var g = Graphics.FromImage(tmp))
                        {
                            g.Clear(Color.Black);
                            g.CompositingQuality = CompositingQuality.HighQuality;
                            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                            g.SmoothingMode = SmoothingMode.HighQuality;

                            float scale = Math.Min((float)TargetWidth / src.Width, (float)TargetHeight / src.Height);
                            int drawW = (int)Math.Round(src.Width * scale);
                            int drawH = (int)Math.Round(src.Height * scale);
                            int offsetX = (TargetWidth - drawW) / 2;
                            int offsetY = (TargetHeight - drawH) / 2;
                            var destRect = new Rectangle(offsetX, offsetY, drawW, drawH);

                            // Draw the source into tmp (preserves color as-is)
                            g.DrawImage(src, destRect, 0, 0, src.Width, src.Height, GraphicsUnit.Pixel);

                            // If source was 8bpp indexed BMP, convert tmp -> 8bpp preserving original palette
                            if (src.PixelFormat == PixelFormat.Format8bppIndexed)
                            {
                                using (var dest = new Bitmap(TargetWidth, TargetHeight, PixelFormat.Format8bppIndexed))
                                {
                                    // copy palette (truncate or pad as needed)
                                    var destPal = dest.Palette;
                                    var srcPal = src.Palette;
                                    int count = Math.Min(destPal.Entries.Length, srcPal.Entries.Length);
                                    for (int i = 0; i < count; i++) destPal.Entries[i] = srcPal.Entries[i];
                                    dest.Palette = destPal;

                                    Convert24bppTo8bppWithPalette(tmp, dest, dest.Palette.Entries);

                                    string outName = Path.Combine(outputFolder, Path.GetFileNameWithoutExtension(file) + "_280x248_preserved.bmp");
                                    dest.Save(outName, ImageFormat.Bmp);
                                    Console.WriteLine("Saved: " + outName);
                                }
                            }
                            else if ((src.PixelFormat & PixelFormat.Indexed) != 0)
                            {
                                // Other indexed formats are uncommon; fallback to 24bpp output while preserving colors
                                using (var dest = new Bitmap(tmp))
                                {
                                    string outName = Path.Combine(outputFolder, Path.GetFileNameWithoutExtension(file) + "_280x248_24bpp.bmp");
                                    dest.Save(outName, ImageFormat.Bmp);
                                    Console.WriteLine("Saved (fallback 24bpp): " + outName);
                                }
                            }
                            else
                            {
                                // Non-indexed: create destination with same pixel format (if supported) and draw into it
                                PixelFormat outFmt = src.PixelFormat;
                                // Some pixel formats are not supported for the Bitmap ctor; fall back to 32bpp if necessary
                                if (outFmt == PixelFormat.Undefined || outFmt == PixelFormat.DontCare)
                                    outFmt = PixelFormat.Format24bppRgb;

                                using (var dest = new Bitmap(TargetWidth, TargetHeight, outFmt))
                                using (var g2 = Graphics.FromImage(dest))
                                {
                                    g2.Clear(Color.Black);
                                    g2.CompositingQuality = CompositingQuality.HighQuality;
                                    g2.InterpolationMode = InterpolationMode.HighQualityBicubic;
                                    g2.SmoothingMode = SmoothingMode.HighQuality;
                                    g2.DrawImage(tmp, 0, 0, TargetWidth, TargetHeight);

                                    string outName = Path.Combine(outputFolder, Path.GetFileNameWithoutExtension(file) + "_280x248_preserved.bmp");
                                    dest.Save(outName, ImageFormat.Bmp);
                                    Console.WriteLine("Saved: " + outName);
                                }
                            }
                        }
                    }
                }
                catch (Exception ex)
                {
                    Console.WriteLine($"Failed to process '{file}': {ex.Message}");
                }
            }

            Console.WriteLine("Done.");
        }

        private static void Convert24bppTo8bppWithPalette(Bitmap src24, Bitmap dst8, Color[] palette)
        {
            // src24: Format24bppRgb, dst8: Format8bppIndexed with dst.Palette already set
            var srcData = src24.LockBits(new Rectangle(0, 0, src24.Width, src24.Height), ImageLockMode.ReadOnly, PixelFormat.Format24bppRgb);
            var dstData = dst8.LockBits(new Rectangle(0, 0, dst8.Width, dst8.Height), ImageLockMode.WriteOnly, PixelFormat.Format8bppIndexed);

            try
            {
                int sw = srcData.Width, sh = srcData.Height;
                int sStride = srcData.Stride;
                int dStride = dstData.Stride;
                IntPtr sPtr = srcData.Scan0;
                IntPtr dPtr = dstData.Scan0;
                byte[] sRow = new byte[sStride];
                byte[] dRow = new byte[dStride];

                // Precompute palette RGB array
                int palCount = palette.Length;
                int[] palR = new int[palCount];
                int[] palG = new int[palCount];
                int[] palB = new int[palCount];
                for (int i = 0; i < palCount; i++)
                {
                    palR[i] = palette[i].R;
                    palG[i] = palette[i].G;
                    palB[i] = palette[i].B;
                }

                for (int y = 0; y < sh; y++)
                {
                    Marshal.Copy(IntPtr.Add(sPtr, y * sStride), sRow, 0, sStride);
                    // for each pixel find nearest palette index (squared distance)
                    for (int x = 0; x < sw; x++)
                    {
                        int idx = x * 3;
                        int b = sRow[idx + 0];
                        int g = sRow[idx + 1];
                        int r = sRow[idx + 2];

                        int best = 0;
                        int bestDist = int.MaxValue;
                        for (int p = 0; p < palCount; p++)
                        {
                            int dr = r - palR[p];
                            int dg = g - palG[p];
                            int db = b - palB[p];
                            int dist = dr * dr + dg * dg + db * db;
                            if (dist < bestDist)
                            {
                                bestDist = dist;
                                best = p;
                                if (dist == 0) break;
                            }
                        }

                        dRow[x] = (byte)best;
                    }

                    Marshal.Copy(dRow, 0, IntPtr.Add(dPtr, y * dStride), dStride);
                }
            }
            finally
            {
                src24.UnlockBits(srcData);
                dst8.UnlockBits(dstData);
            }
        }

        private static string PromptForFolder()
        {
            Console.Write("Enter folder path containing images: ");
            return Console.ReadLine().Trim('"');
        }
    }
}
