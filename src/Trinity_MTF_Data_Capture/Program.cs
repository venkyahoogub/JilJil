using System;
using System.Collections.Generic;
using System.Threading;
using System.IO;
using Thorlabs.MotionControl.DeviceManagerCLI;
using Thorlabs.MotionControl.KCube.StepperMotorCLI;

namespace Trinity_MTF_Data_Capture
{
    internal class Program
    {
        static void Main(string[] args)
        {
            string defaultPostCalibPath = @"C:\BG_setup\PostUltraCalSetup.bgSetup";
            Console.WriteLine($"Enter path to save post-calibration setup (press Enter to use default):");
            Console.WriteLine($"  Default: {defaultPostCalibPath}");
            Console.Write("Path: ");
            string inputPath = Console.ReadLine();
            string postCalibSetupPath = string.IsNullOrWhiteSpace(inputPath) ? defaultPostCalibPath : inputPath.Trim();

            // Build Device List
            DeviceManagerCLI.BuildDeviceList();
            List<string> serialNo = DeviceManagerCLI.GetDeviceList();

            if (serialNo.Count == 0)
            {
                Console.WriteLine("No Thorlabs devices detected.");
                return;
            }

            Console.WriteLine($"Thorlabs Serial: {serialNo[0]}");
            string serial = serialNo[0];

            // Create and connect to Thorlabs Stepper Stage
            KCubeStepper device = KCubeStepper.CreateKCubeStepper(serial);
            Console.WriteLine($"Device Object: {device}");

            Thread.Sleep(500);
            device.Connect(serial);
            device.WaitForSettingsInitialized(20000);

            // Initialize Device and Load Settings
            device.StartPolling(250);
            device.EnableDevice();
            Thread.Sleep(500);

            var motorConfiguration = device.LoadMotorConfiguration(serial);
            Console.WriteLine($"Motor Configuration Loaded: {motorConfiguration}");

            // Homing Physical Stage
            Console.WriteLine("Homing stage...");
            device.Home(60000);
            Console.WriteLine("-Homed-");

            // Open the BeamGage automation connection ONCE before starting operations
            using (var beamGage = new BeamGageService())
            {
                try
                {
                    Console.WriteLine("Connecting and initializing BeamGage...");
                    beamGage.Initialize();

                    // Perform UltraCal Calibration
                    Console.WriteLine("Block light to camera. Press any key to start UltraCal calibration...");
                    Console.ReadKey();
                    Console.WriteLine("Calibrating...");
                    beamGage.PerformUltraCal();
                    Console.WriteLine("UltraCal completed successfully.");

                    // Prompt user to update frame format in the GUI before proceeding with capture loop

                    Console.WriteLine("Unblock light to camera. ");
                    Console.ForegroundColor = ConsoleColor.Yellow;
                    Console.WriteLine("\n========================================================");
                    Console.WriteLine("ATTENTION: Please switch to the BeamGage GUI window.");
                    Console.WriteLine("Change the frame format to your desired Custom Frame Format.");
                    Console.WriteLine("Once updated in the GUI, press any key here to continue ");
                    Console.WriteLine("and save the setup file...");
                    Console.WriteLine("========================================================");
                    Console.ResetColor();
                    Console.ReadKey();
                    Console.WriteLine();

                    // Save the updated configuration profile
                    beamGage.SaveCurrentSetup(postCalibSetupPath);
                    Console.WriteLine($"Post-calibration setup saved to: {postCalibSetupPath}");

                    Console.WriteLine("Press any key to begin motion-capture loop...");
                    Console.ReadKey();

                    // Capture Loop: 25 structural positions
                    for (int i = 0; i <= 24; i++)
                    {
                        Console.WriteLine($"--- Step {i} of 24 ---");

                        Console.WriteLine("Capturing frame at current position...");
                        string savedPath = beamGage.CaptureFrame();
                        Console.WriteLine($"Successfully saved: {savedPath}");

                        // Move to the next indexing position 
                        Thread.Sleep(2000);
                        Console.WriteLine($"Moving to position {i}...");
                        device.MoveTo(i, 10000);
                        Thread.Sleep(2000);
                    }
                }
                catch (Exception ex)
                {
                    Console.ForegroundColor = ConsoleColor.Red;
                    Console.WriteLine($"Critical Error: {ex.Message}");
                    Console.ResetColor();
                }
                finally
                {
                    // Clean up camera object reference
                    beamGage.Disconnect();
                    Console.WriteLine("BeamGage instance closed.");
                }
            } // beamGage.Dispose() is explicitly triggered here

            // Return physical stage to a safe staging zone
            Console.WriteLine("Returning stage to home position...");
            device.Home(60000);
            Console.WriteLine("Execution complete. Press any key to exit.");
            Console.ReadKey();
        }
    }
}
