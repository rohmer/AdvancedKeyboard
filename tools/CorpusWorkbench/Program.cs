namespace CorpusWorkbench;

internal static class Program
{
    [STAThread]
    private static int Main(string[] args)
    {
        Application.SetHighDpiMode(HighDpiMode.SystemAware);
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        if (args is ["--smoke-test", var report])
        {
            try
            {
                string path = Path.GetFullPath(report);
                Directory.CreateDirectory(Path.GetDirectoryName(path)!);
                using var form = new WorkbenchForm(new WorkspaceSettingsStore(path + ".workspace.json"));
                var pages = form.SmokePages();
                File.WriteAllText(path, System.Text.Json.JsonSerializer.Serialize(new
                {
                    ok = true, status = "passed", pointerBits = IntPtr.Size * 8,
                    version = Application.ProductVersion, pages,
                    selfContained = File.Exists(Path.Combine(AppContext.BaseDirectory, "coreclr.dll")),
                    icon = new { resource = WorkbenchForm.IconResourceName, sha256 = WorkbenchForm.IconResourceHash(),
                        width = form.Icon?.Width ?? 0, height = form.Icon?.Height ?? 0 },
                }, new System.Text.Json.JsonSerializerOptions { WriteIndented = true }));
                return 0;
            }
            catch (Exception error)
            {
                File.WriteAllText(Path.GetFullPath(report), System.Text.Json.JsonSerializer.Serialize(new { ok = false, error = error.Message }));
                return 1;
            }
        }
        if (args.Length != 0) return 2;
        Application.Run(new WorkbenchForm());
        return 0;
    }
}
