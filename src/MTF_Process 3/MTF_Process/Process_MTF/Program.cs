using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;

namespace SlantedEdgeMtfCalculator
{
    class Program
    {
        // Image Dimensions Constraints
        private const int TargetWidth = 280;
        private const int TargetHeight = 248;

        // Physical Parameters
        private const double PixelSizeMm = 0.036; // 36 microns
        private const double TargetLpMm = 1.5;    // Target frequency in lp/mm

        // Processing parameter: central rows to use for ISO 12233 calculation
        private const int CentralRowCount = 50;

        static void Main(string[] args)
        {
            Console.WriteLine("====================================================");
            Console.WriteLine("    ISO 12233 Slanted-Edge Row-by-Row MTF Engine    ");
            Console.WriteLine("====================================================\n");

            // Prompt user for the processing directory
            Console.Write("Enter path to directory containing BMP images: ");
            string directoryPath = Console.ReadLine();

            if (!Directory.Exists(directoryPath))
            {
                Console.ForegroundColor = ConsoleColor.Red;
                Console.WriteLine($"Error: Directory '{directoryPath}' does not exist.");
                Console.ResetColor();
                Console.ReadKey();
                return;
            }

            // Retrieve all matching bitmap files
            string[] bmpFiles = Directory.GetFiles(directoryPath, "*.bmp");
            if (bmpFiles.Length == 0)
            {
                Console.ForegroundColor = ConsoleColor.Yellow;
                Console.WriteLine("No .bmp files found in the specified folder.");
                Console.ResetColor();
                Console.ReadKey();
                return;
            }

            // Initialize collections to cache CSV-bound data strings
            var resultsLog = new List<Tuple<string, double>>();

            // Generate standard CSV output path matching execution timestamp
            string csvPath = Path.Combine(directoryPath, $"MTF_Results_{DateTime.Now:yyyyMMdd_HHmmss}.csv");

            Console.WriteLine($"\nProcessing {bmpFiles.Length} images...\n");
            Console.WriteLine($"{"Filename",-35} | {"MTF @ 1.5 lp/mm",-15}");
            Console.WriteLine(new string('-', 55));

            foreach (string file in bmpFiles)
            {
                string filename = Path.GetFileName(file);
                try
                {
                    using (Bitmap bmp = new Bitmap(file))
                    {
                        // Verify rigorous resolution requirements are met
                        if (bmp.Width != TargetWidth || bmp.Height != TargetHeight)
                        {
                            Console.ForegroundColor = ConsoleColor.DarkYellow;
                            Console.WriteLine($"{filename,-35} | Skipped (Invalid Size: {bmp.Width}x{bmp.Height})");
                            Console.ResetColor();
                            continue;
                        }

                        // Execute the slanted edge processing pipeline (uses central rows)
                        double mtfValue = CalculateSlantedEdgeMtf(bmp);

                        // Save results
                        resultsLog.Add(new Tuple<string, double>(filename, mtfValue));
                        Console.WriteLine($"{filename,-35} | {mtfValue:F4}");
                    }
                }
                catch (Exception ex)
                {
                    Console.ForegroundColor = ConsoleColor.Red;
                    Console.WriteLine($"{filename,-35} | Error: {ex.Message}");
                    Console.ResetColor();
                }
            }

            // Flush results collection into a structured CSV tracking format
            WriteResultsToCsv(csvPath, resultsLog);

            Console.ForegroundColor = ConsoleColor.Green;
            Console.WriteLine($"\nProcessing complete! Results exported to:");
            Console.WriteLine($"{csvPath}");
            Console.ResetColor();

            Console.WriteLine("\nPress any key to exit.");
            Console.ReadKey();
        }

        /// <summary>
        /// Coordinates the ISO 12233 slanted edge workflow: extracts rows, calculates centroids,
        /// performs subpixel binning (4x), differentiates to LSF, windows, and computes MTF.
        /// Uses the central rows specified by CentralRowCount (or fewer if image is smaller).
        /// </summary>
        private static double CalculateSlantedEdgeMtf(Bitmap bmp)
        {
            int width = bmp.Width;
            int height = bmp.Height;

            // Determine central row window
            int rowsToUse = Math.Min(CentralRowCount, height);
            int startRow = Math.Max(0, (height - rowsToUse) / 2);

            // Step 1: Extract greyscale luminance tracking representations of rows
            double[][] imageRows = ConvertBitmapToLuminanceRows(bmp);

            // Step 2: Extract edge centroid positions per selected line via raw numeric derivatives
            double[] edgeCentroids = new double[rowsToUse];
            double[] rowIndices = new double[rowsToUse];

            for (int i = 0; i < rowsToUse; i++)
            {
                int y = startRow + i;
                edgeCentroids[i] = FindRowEdgeCentroid(imageRows[y]);
                rowIndices[i] = y; // preserve original image coordinate for regression
            }

            // Step 3: Use Linear Regression to isolate true edge trajectory (Slope & Intercept)
            FitLinearTrend(rowIndices, edgeCentroids, out double slope, out double intercept);

            // Step 4: Map every continuous coordinate point from the selected rows into 4x oversampled spatial bins
            int binsPerPixel = 4;
            int totalBins = width * binsPerPixel;
            double[] binAccumulator = new double[totalBins];
            int[] binCounts = new int[totalBins];

            for (int i = 0; i < rowsToUse; i++)
            {
                int y = startRow + i;
                // Calculated dynamic precise structural center for the designated line (in image coordinates)
                double calculatedCenter = (slope * y) + intercept;

                for (int x = 0; x < width; x++)
                {
                    // Compute spatial position relative to the local fitted line center
                    double relativePosition = (x - calculatedCenter);

                    // Re-align global offset onto center index coordinates for tracking arrays
                    double subpixelPosition = relativePosition + (width / 2.0);
                    int binIndex = (int)Math.Floor(subpixelPosition * binsPerPixel);

                    if (binIndex >= 0 && binIndex < totalBins)
                    {
                        binAccumulator[binIndex] += imageRows[y][x];
                        binCounts[binIndex]++;
                    }
                }
            }

            // Step 5: Normalize and interpolate isolated bins into an Edge Spread Function (ESF)
            List<double> esf = new List<double>();
            for (int i = 0; i < totalBins; i++)
            {
                if (binCounts[i] > 0)
                {
                    esf.Add(binAccumulator[i] / binCounts[i]);
                }
                // If a bin has no points, we skip or use a simple fallback to maintain continuity
                else if (esf.Count > 0)
                {
                    esf.Add(esf[esf.Count - 1]);
                }
            }

            // Step 6: Differentiate the ESF profile to compute the Line Spread Function (LSF)
            double[] lsf = new double[Math.Max(0, esf.Count - 1)];
            for (int i = 0; i < lsf.Length; i++)
            {
                lsf[i] = esf[i + 1] - esf[i]; // Derivative calculation
            }

            // Step 7: Apply a Hamming Window over the isolated Line Spread Function to eliminate edge leakage truncation
            double[] windowedLsf = ApplyHammingWindow(lsf);

            // Step 8: Perform Discrete Fourier Transform to solve for target MTF spatial tracking frequency
            // Spatial Frequency in Cycles per dynamic scaled oversampled element
            double cyclesPerOversampledPixel = TargetLpMm * (PixelSizeMm / binsPerPixel);

            double mtfValue = ComputeSinglePointDftMtf(windowedLsf, cyclesPerOversampledPixel);
            return mtfValue;
        }

        /// <summary>
        /// Converts the image pixels into a double matrix based on standard CCIR 601 grayscale weights.
        /// </summary>
        private static double[][] ConvertBitmapToLuminanceRows(Bitmap bmp)
        {
            double[][] data = new double[bmp.Height][];
            BitmapData bmpData = bmp.LockBits(new Rectangle(0, 0, bmp.Width, bmp.Height),
                ImageLockMode.ReadOnly,
                System.Drawing.Imaging.PixelFormat.Format32bppRgb);

            int stride = bmpData.Stride;
            IntPtr scan0 = bmpData.Scan0;
            int absStride = Math.Abs(stride);
            int bytes = absStride * bmp.Height;

            // Copy unmanaged scanline bytes into a managed buffer (avoids unsafe code / pointers)
            byte[] buffer = new byte[bytes];
            Marshal.Copy(scan0, buffer, 0, bytes);

            for (int y = 0; y < bmp.Height; y++)
            {
                data[y] = new double[bmp.Width];
                int rowOffset = y * stride;
                // If stride is negative, normalize the offset into the managed buffer indexing
                if (rowOffset < 0) rowOffset += bytes;

                for (int x = 0; x < bmp.Width; x++)
                {
                    int idx = rowOffset + (x * 4);
                    byte b = buffer[idx];
                    byte g = buffer[idx + 1];
                    byte r = buffer[idx + 2];

                    // CCIR 601 weights for calculating luminance
                    data[y][x] = (0.299 * r) + (0.587 * g) + (0.114 * b);
                }
            }

            bmp.UnlockBits(bmpData);
            return data;
        }

        /// <summary>
        /// Locates the sub-pixel edge centroid within a single row profile using a 
        /// localized center-of-mass calculation over the numeric first derivative.
        /// </summary>
        private static double FindRowEdgeCentroid(double[] rowData)
        {
            int length = rowData.Length;
            double[] derivative = new double[length - 1];
            double maxDeriv = 0;
            int maxIdx = 0;

            // Compute first-order finite differences
            for (int i = 0; i < length - 1; i++)
            {
                derivative[i] = Math.Abs(rowData[i + 1] - rowData[i]);
                if (derivative[i] > maxDeriv)
                {
                    maxDeriv = derivative[i];
                    maxIdx = i;
                }
            }

            // Window local region of interest around the max derivative peak to compute subpixel centroid
            int windowRadius = 3;
            int start = Math.Max(0, maxIdx - windowRadius);
            int end = Math.Min(derivative.Length - 1, maxIdx + windowRadius);

            double sumWeights = 0;
            double sumMoments = 0;

            for (int i = start; i <= end; i++)
            {
                sumWeights += derivative[i];
                sumMoments += derivative[i] * i;
            }

            // Return subpixel shift mapping along pixel rows
            return sumWeights > 0 ? (sumMoments / sumWeights) + 0.5 : maxIdx;
        }

        /// <summary>
        /// Performs simple linear regression (least squares fitting) to map the continuous slanted line.
        /// </summary>
        private static void FitLinearTrend(double[] x, double[] y, out double slope, out double intercept)
        {
            int n = x.Length;
            double sumX = x.Sum();
            double sumY = y.Sum();
            double sumXSq = x.Sum(val => val * val);
            double sumXY = 0;

            for (int i = 0; i < n; i++)
            {
                sumXY += x[i] * y[i];
            }

            double denominator = (n * sumXSq) - (sumX * sumX);
            if (Math.Abs(denominator) < 1e-8)
            {
                slope = 0;
                intercept = y.Average();
                return;
            }

            slope = ((n * sumXY) - (sumX * sumY)) / denominator;
            intercept = (sumY - (slope * sumX)) / n;
        }

        /// <summary>
        /// Applies a standard Hamming Window over the localized array to prevent boundary noise leakage.
        /// </summary>
        private static double[] ApplyHammingWindow(double[] data)
        {
            int n = data.Length;
            double[] result = new double[n];
            for (int i = 0; i < n; i++)
            {
                double windowValue = 0.54 - 0.46 * Math.Cos((2 * Math.PI * i) / (n - 1));
                result[i] = data[i] * windowValue;
            }
            return result;
        }

        /// <summary>
        /// Evaluates a single-point Discrete Fourier Transform (DFT) component 
        /// at the target physical frequency and yields the normalized magnitude result.
        /// </summary>
        private static double ComputeSinglePointDftMtf(double[] lsf, double targetCyclesPerSample)
        {
            double realPartTarget = 0;
            double imagPartTarget = 0;
            double totalWeightLsf = 0;

            for (int n = 0; n < lsf.Length; n++)
            {
                double angle = 2 * Math.PI * targetCyclesPerSample * n;
                realPartTarget += lsf[n] * Math.Cos(angle);
                imagPartTarget += lsf[n] * Math.Sin(angle);
                totalWeightLsf += lsf[n];
            }

            // Protection against zero denominators on empty images
            if (Math.Abs(totalWeightLsf) < 1e-8) return 0;

            // Absolute magnitude of the target component
            double targetMagnitude = Math.Sqrt((realPartTarget * realPartTarget) + (imagPartTarget * imagPartTarget));

            // MTF normalized relative to the DC base component amplitude (Frequency = 0)
            return targetMagnitude / Math.Abs(totalWeightLsf);
        }

        /// <summary>
        /// Writes processing tracking lists out into clean standard CSV flat file logs.
        /// </summary>
        private static void WriteResultsToCsv(string path, List<Tuple<string, double>> dataset)
        {
            StringBuilder sb = new StringBuilder();
            sb.AppendLine("Filename,MTF_Value_At_1.5_lp_mm");

            foreach (var record in dataset)
            {
                // Encapsulate strings cleanly inside safe tracking CSV records
                string cleanName = record.Item1.Contains(",") ? $"\"{record.Item1}\"" : record.Item1;
                sb.AppendLine($"{cleanName},{record.Item2:F6}");
            }

            File.WriteAllText(path, sb.ToString(), Encoding.UTF8);
        }
    }
}
