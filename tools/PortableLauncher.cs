// Built with the .NET Framework compiler included in Windows 10/11.
using System;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Security.Cryptography;
using System.Windows.Forms;

[assembly: AssemblyTitle("QuotaBar")]
[assembly: AssemblyProduct("QuotaBar")]

internal static class PortableLauncher
{
    private static string Prepare()
    {
        var assembly = Assembly.GetExecutingAssembly();
        var root = Path.Combine(Environment.GetFolderPath(
            Environment.SpecialFolder.LocalApplicationData), "QuotaBar", "WinUI");
        using (var stream = assembly.GetManifestResourceStream("payload.zip"))
        using (var sha = SHA256.Create())
        {
            var version = BitConverter.ToString(sha.ComputeHash(stream)).Replace("-", "").Substring(0, 24);
            var target = Path.Combine(root, version);
            if (Directory.Exists(target)) return target;

            // Publish only complete trees, even with simultaneous double-clicks.
            var stage = Path.Combine(root, Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(stage);
            try
            {
                stream.Position = 0;
                using (var archive = new ZipArchive(stream, ZipArchiveMode.Read))
                    archive.ExtractToDirectory(stage);
                try { Directory.Move(stage, target); }
                catch (IOException) { if (!Directory.Exists(target)) throw; }
            }
            finally
            {
                if (Directory.Exists(stage)) Directory.Delete(stage, true);
            }
            return target;
        }
    }

    [STAThread]
    private static int Main(string[] args)
    {
        try
        {
            var dir = Prepare();
            Process.Start(new ProcessStartInfo(Path.Combine(dir, "QuotaBar.WinUI.exe"))
            {
                WorkingDirectory = dir,
                UseShellExecute = false,
                Arguments = Array.IndexOf(args, "--demo") >= 0 ? "--demo" : ""
            });
            return 0;
        }
        catch (Exception ex)
        {
            MessageBox.Show("无法启动 QuotaBar。\n" + ex.Message, "QuotaBar",
                MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }
}
