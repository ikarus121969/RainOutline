using System;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Windows.Forms;
using Microsoft.Win32;

internal static class Installer
{
    private const string Title = "RainOutline Setup";

    [STAThread]
    private static void Main(string[] args)
    {
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        if (args.Length == 2 && args[0] == "--install")
        {
            Install(args[1], false, null);
            return;
        }

        using (var window = new Form())
        using (var icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath))
        using (var path = new TextBox())
        using (var browse = new Button())
        using (var ok = new Button())
        {
            window.Text = Title;
            window.Icon = icon;
            window.StartPosition = FormStartPosition.CenterScreen;
            window.AutoScaleMode = AutoScaleMode.Font;
            window.ClientSize = new Size(580, 93);
            window.MinimumSize = new Size(465, 132);
            window.MaximizeBox = false;
            window.FormBorderStyle = FormBorderStyle.FixedDialog;
            path.Text = FindNotepadPlusPlus();
            path.SetBounds(14, 41, 359, 24);
            path.AccessibleName = "Notepad++ installation folder";
            browse.Text = "Browse...";
            browse.SetBounds(382, 39, 90, 27);
            browse.Click += delegate {
                using (var picker = new FolderBrowserDialog())
                {
                    picker.Description = "Select the folder containing notepad++.exe.";
                    picker.ShowNewFolderButton = false;
                    var current = Environment.ExpandEnvironmentVariables(path.Text.Trim().Trim('"'));
                    if (Directory.Exists(current)) picker.SelectedPath = current;
                    if (picker.ShowDialog(window) == DialogResult.OK) path.Text = picker.SelectedPath;
                }
            };
            ok.Text = "OK";
            ok.SetBounds(481, 39, 85, 27);
            ok.Click += delegate { if (Install(path.Text, true, window)) window.Close(); };
            window.Controls.Add(new Label {
                Text = "Please select the installation-directory of Notepad++", Left = 14, Top = 16, AutoSize = true
            });
            window.Controls.Add(path);
            window.Controls.Add(browse);
            window.Controls.Add(ok);
            window.AcceptButton = ok;
            Application.Run(window);
        }
    }

    private static string FindNotepadPlusPlus()
    {
        const string appPath = @"SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\notepad++.exe";
        foreach (var hive in new[] { RegistryHive.CurrentUser, RegistryHive.LocalMachine })
        {
            foreach (var view in new[] { RegistryView.Registry64, RegistryView.Registry32 })
            {
                using (var root = RegistryKey.OpenBaseKey(hive, view))
                using (var key = root.OpenSubKey(appPath))
                {
                    var executable = key == null ? null : key.GetValue(null) as string;
                    if (!String.IsNullOrWhiteSpace(executable))
                    {
                        executable = Environment.ExpandEnvironmentVariables(executable.Trim().Trim('"'));
                        if (File.Exists(executable)) return Path.GetDirectoryName(executable);
                    }
                }
            }
        }

        foreach (var variable in new[] { "ProgramW6432", "ProgramFiles", "ProgramFiles(x86)", "LOCALAPPDATA" })
        {
            var root = Environment.GetEnvironmentVariable(variable);
            if (String.IsNullOrEmpty(root)) continue;
            var folder = Path.Combine(root, variable == "LOCALAPPDATA" ? @"Programs\Notepad++" : "Notepad++");
            if (File.Exists(Path.Combine(folder, "notepad++.exe"))) return folder;
        }

        foreach (var process in Process.GetProcessesByName("notepad++"))
        {
            using (process)
            {
                try { return Path.GetDirectoryName(process.MainModule.FileName); }
                catch (Win32Exception) { }
                catch (InvalidOperationException) { }
            }
        }
        return String.Empty;
    }

    private static string ResourceFor(string executable)
    {
        using (var reader = new BinaryReader(File.OpenRead(executable)))
        {
            if (reader.ReadUInt16() != 0x5a4d) throw new InvalidDataException("Invalid Notepad++ executable.");
            reader.BaseStream.Position = 0x3c;
            reader.BaseStream.Position = reader.ReadUInt32();
            if (reader.ReadUInt32() != 0x4550) throw new InvalidDataException("Invalid Notepad++ executable.");
            switch (reader.ReadUInt16())
            {
                case 0x014c: return "RainOutline.x86";
                case 0x8664: return "RainOutline.x64";
                default: throw new NotSupportedException("RainOutline supports x86 and x64 Notepad++.");
            }
        }
    }

    private static bool Install(string input, bool allowElevation, IWin32Window owner)
    {
        var folder = String.Empty;
        try
        {
            if (String.IsNullOrWhiteSpace(input))
                throw new ArgumentException("Enter the folder that contains notepad++.exe.");
            folder = Path.GetFullPath(Environment.ExpandEnvironmentVariables(input.Trim().Trim('"')));
            var executable = Path.Combine(folder, "notepad++.exe");
            if (!File.Exists(executable))
                throw new FileNotFoundException("The selected folder does not contain notepad++.exe.");
            var resource = ResourceFor(executable);
            CopyPlugin(folder, resource);
            MessageBox.Show(owner, "RainOutline was installed. Restart Notepad++ to load it.", Title,
                MessageBoxButtons.OK, MessageBoxIcon.Information);
            return true;
        }
        catch (UnauthorizedAccessException error)
        {
            if (!allowElevation || folder.Length == 0)
            {
                MessageBox.Show(owner, error.Message, Title, MessageBoxButtons.OK, MessageBoxIcon.Error);
                return false;
            }
            try
            {
                Process.Start(new ProcessStartInfo(Application.ExecutablePath,
                    "--install \"" + Path.Combine(folder, ".") + "\"") {
                    UseShellExecute = true, Verb = "runas"
                });
                return true;
            }
            catch (Win32Exception elevationError)
            {
                MessageBox.Show(owner, elevationError.Message, Title, MessageBoxButtons.OK, MessageBoxIcon.Error);
                return false;
            }
        }
        catch (Exception error)
        {
            var message = error.Message;
            if (error is IOException && (error.HResult & 0xffff) == 32)
                message = "Close the selected Notepad++ instance and try again.";
            MessageBox.Show(owner, message, Title, MessageBoxButtons.OK, MessageBoxIcon.Error);
            return false;
        }
    }

    private static void CopyPlugin(string folder, string resource)
    {
        var directory = Path.Combine(folder, "plugins", "RainOutline");
        Directory.CreateDirectory(directory);
        var destination = Path.Combine(directory, "RainOutline.dll");
        var temporary = Path.Combine(directory, Guid.NewGuid().ToString("N") + ".tmp");
        try
        {
            using (var dll = Assembly.GetExecutingAssembly().GetManifestResourceStream(resource))
            using (var output = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write))
                dll.CopyTo(output);
            if (File.Exists(destination)) File.Replace(temporary, destination, null);
            else File.Move(temporary, destination);
        }
        finally
        {
            if (File.Exists(temporary)) File.Delete(temporary);
        }
    }
}
