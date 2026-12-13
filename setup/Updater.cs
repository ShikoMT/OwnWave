// Actualizaciones desde GitHub: busca la ultima version publicada (releases), baja el instalador nuevo
// y lo pone en el lugar del viejo. Despues el Setup nuevo instala solo el mod nuevo en el juego.
using System;
using System.Diagnostics;
using System.IO;
using System.Net;
using System.Text.RegularExpressions;
using System.Threading;

namespace OwnWave
{
    static class Updater
    {
        // Repositorio donde se publican las versiones ("cuenta/OwnWave"). Vacio = sin actualizaciones.
        public const string Repo = "ShikoMT/OwnWave";

        public class Release { public string Version, Url, Notes, Page; }

        // "1.10.0" > "1.9.2". Lo que no se entiende cuenta como 0.
        public static int Compare(string a, string b)
        {
            var pa = (a ?? "").TrimStart('v', 'V').Split('.');
            var pb = (b ?? "").TrimStart('v', 'V').Split('.');
            for (int i = 0; i < Math.Max(pa.Length, pb.Length); i++)
            {
                int x = 0, y = 0;
                if (i < pa.Length) int.TryParse(Regex.Match(pa[i], @"\d+").Value, out x);
                if (i < pb.Length) int.TryParse(Regex.Match(pb[i], @"\d+").Value, out y);
                if (x != y) return x.CompareTo(y);
            }
            return 0;
        }

        static string Unescape(string s) { return Regex.Unescape(s ?? ""); }

        // La ultima version publicada, o null si no hay internet / no hay versiones / no esta configurado.
        public static Release Latest()
        {
            if (string.IsNullOrEmpty(Repo)) return null;
            try
            {
                ServicePointManager.SecurityProtocol |= (SecurityProtocolType)3072;  // TLS 1.2
                var req = (HttpWebRequest)WebRequest.Create("https://api.github.com/repos/" + Repo + "/releases/latest");
                req.UserAgent = "OwnWave-Setup";
                req.Accept = "application/vnd.github+json";
                req.Timeout = 8000;
                string json;
                using (var resp = req.GetResponse())
                using (var r = new StreamReader(resp.GetResponseStream())) json = r.ReadToEnd();
                var rel = new Release
                {
                    Version = Regex.Match(json, "\"tag_name\"\\s*:\\s*\"([^\"]+)\"").Groups[1].Value.TrimStart('v', 'V'),
                    Notes = Unescape(Regex.Match(json, "\"body\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)*)\"").Groups[1].Value),
                    Page = Unescape(Regex.Match(json, "\"html_url\"\\s*:\\s*\"([^\"]+/releases/tag/[^\"]+)\"").Groups[1].Value),
                };
                // El instalador: el .exe de la version (GitHub cambia los espacios del nombre por puntos).
                foreach (Match m in Regex.Matches(json, "\"browser_download_url\"\\s*:\\s*\"([^\"]+\\.exe)\""))
                {
                    rel.Url = Unescape(m.Groups[1].Value);
                    if (rel.Url.IndexOf("Setup", StringComparison.OrdinalIgnoreCase) >= 0) break;
                }
                return rel.Version.Length > 0 && rel.Url != null ? rel : null;
            }
            catch { return null; }
        }

        // Baja el instalador nuevo y lo arranca para que reemplace a este. Devuelve false si fallo.
        public static bool DownloadAndRun(Release rel, out string error)
        {
            error = null;
            try
            {
                string dir = Path.Combine(Path.GetTempPath(), "OwnWave-actualizacion");
                Directory.CreateDirectory(dir);
                string file = Path.Combine(dir, "OwnWave Setup " + rel.Version + ".exe");
                ServicePointManager.SecurityProtocol |= (SecurityProtocolType)3072;
                using (var wc = new WebClient())
                {
                    wc.Headers.Add("User-Agent", "OwnWave-Setup");
                    wc.DownloadFile(rel.Url, file);
                }
                if (new FileInfo(file).Length < 100 * 1024) { error = "el archivo bajado esta incompleto"; return false; }
                string me = Process.GetCurrentProcess().MainModule.FileName;
                Process.Start(new ProcessStartInfo(file, "--update-from \"" + me + "\" " + Process.GetCurrentProcess().Id) { UseShellExecute = false });
                return true;
            }
            catch (Exception ex) { error = ex.Message; return false; }
        }

        // Lo corre el instalador nuevo (desde la carpeta temporal): espera que se cierre el viejo, se copia
        // en su lugar y lo abre. Si no puede reemplazarlo, sigue abierto desde donde esta.
        public static bool FinishUpdate(string oldPath, int oldPid)
        {
            try { Process.GetProcessById(oldPid).WaitForExit(15000); } catch { }
            string me = Process.GetCurrentProcess().MainModule.FileName;
            for (int i = 0; i < 20; i++)
            {
                try
                {
                    File.Copy(me, oldPath, true);
                    Process.Start(new ProcessStartInfo(oldPath, "--updated") { UseShellExecute = false });
                    return true;
                }
                catch { Thread.Sleep(500); }
            }
            return false;
        }
    }
}
