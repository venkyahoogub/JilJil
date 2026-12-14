using Spiricon.Automation;
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Linq;
using System.IO;
using System.Runtime.InteropServices;
using System.Globalization;
using System.Text;

namespace Trinity_MTF_Data_Capture
{
    public interface IBeamGageService : IDisposable
    {
        void Initialize();
        void PerformUltraCal();
        void SaveCurrentSetup(string savePath);
        string CaptureFrame(string outputDirectory = null);
        void Disconnect();
    }

    public class BeamGageService : IBeamGageService, IDisposable
    {
        private AutomatedBeamGage _bg;
        private readonly string _settingsPath = @"C:\BG_setup\PostUltraCalSetup.bgSetup";
        private readonly string _defaultOutputDirectory = @"C:\MTF\";
        private bool _isConnected = false;

        public void Initialize()
        {
            if (_isConnected) return;

            // Initialize automation client
            _bg = new AutomatedBeamGage("ClientOne", true);

            // Load predefined settings
            if (File.Exists(_settingsPath))
            {
                _bg.SaveLoadSetup.LoadSetup(_settingsPath);
            }
            else
            {
                throw new FileNotFoundException($"Setup file not found: {_settingsPath}");
            }

            _isConnected = true;
        }

        public void PerformUltraCal()
        {
            if (!_isConnected || _bg == null)
                throw new InvalidOperationException("BeamGage is not initialized.");

            // Triggers Spiricon background calibration cycle
            _bg.Calibration.Ultracal();
        }

        public void SaveCurrentSetup(string savePath)
        {
            if (!_isConnected || _bg == null)
                throw new InvalidOperationException("BeamGage is not initialized.");

            string directory = Path.GetDirectoryName(savePath);
            if (!string.IsNullOrEmpty(directory) && !Directory.Exists(directory))
            {
                Directory.CreateDirectory(directory);
            }

            // Saves state along with background calibration data
            _bg.SaveLoadSetup.SaveSetup(savePath);
        }

        public string CaptureFrame(string outputDirectory = null)
        {
            if (!_isConnected) Initialize();

            string directory = outputDirectory ?? _defaultOutputDirectory;
            if (!Directory.Exists(directory)) Directory.CreateDirectory(directory);

            string baseName = $"Capture_{DateTime.Now:yyyyMMdd_HHmmss}";
            string bmpFilename = $"{baseName}.bmp";
            string bmpFullPath = Path.Combine(directory, bmpFilename);

            // Get raw frame results
            var frame = _bg.ResultsPriorityFrame;
            double[] frameData = frame.DoubleData;
            int width = frame.Width;
            int height = frame.Height;

            SaveFrameAsGreyscaleBmp(frameData, width, height, bmpFullPath);
            SaveFrameAsAscii(frameData, width, height, Path.ChangeExtension(bmpFullPath, ".txt"));

            return bmpFullPath;
        }

        private void SaveFrameAsGreyscaleBmp(double[] frameData, int width, int height, string filePath)
        {
            using (var bmp = new Bitmap(width, height, PixelFormat.Format8bppIndexed))
            {
                ColorPalette palette = bmp.Palette;
                for (int i = 0; i < 256; i++)
                {
                    palette.Entries[i] = Color.FromArgb(i, i, i);
                }
                bmp.Palette = palette;

                BitmapData bmpData = bmp.LockBits(
                    new Rectangle(0, 0, width, height),
                    ImageLockMode.WriteOnly,
                    bmp.PixelFormat);

                IntPtr ptr = bmpData.Scan0;
                int stride = bmpData.Stride;
                byte[] pixelData = new byte[stride * height];

                double min = frameData.Min();
                double max = frameData.Max();
                double range = max - min;
                if (range < double.Epsilon) range = 1.0;

                for (int y = 0; y < height; y++)
                {
                    for (int x = 0; x < width; x++)
                    {
                        int srcIndex = y * width + x;
                        int destIndex = y * stride + x;
                        double norm = (frameData[srcIndex] - min) / range;
                        norm = Math.Max(0.0, Math.Min(1.0, norm));
                        pixelData[destIndex] = (byte)(norm * 255);
                    }
                }

                Marshal.Copy(pixelData, 0, ptr, pixelData.Length);
                bmp.UnlockBits(bmpData);
                bmp.Save(filePath, ImageFormat.Bmp);
            }
        }

        private void SaveFrameAsAscii(double[] frameData, int width, int height, string filePath)
        {
            // filePath expected to have .txt or desired ascii extension
            string directory = Path.GetDirectoryName(filePath);
            if (!string.IsNullOrEmpty(directory) && !Directory.Exists(directory))
            {
                Directory.CreateDirectory(directory);
            }

            using (var sw = new StreamWriter(filePath, false, Encoding.UTF8))
            {
                // Header with metadata
                sw.WriteLine($"# Width: {width}, Height: {height}, Captured: {DateTime.Now:O}");
                sw.WriteLine("# Each following line is a row; values are raw doubles (InvariantCulture), comma-separated.");

                for (int y = 0; y < height; y++)
                {
                    var sb = new StringBuilder(width * 8);
                    for (int x = 0; x < width; x++)
                    {
                        if (x > 0) sb.Append(',');
                        sb.Append(frameData[y * width + x].ToString(CultureInfo.InvariantCulture));
                    }
                    sw.WriteLine(sb.ToString());
                }
            }
        }

        public void Disconnect()
        {
            if (_bg != null)
            {
                _isConnected = false;
                _bg = null;
            }
        }

        public void Dispose()
        {
            Disconnect();
        }
    }
}
