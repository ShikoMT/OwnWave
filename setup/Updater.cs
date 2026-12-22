// Aviso de versiones nuevas desde GitHub: consulta releases/latest y abre la pagina de descarga.
using System;
using System.Diagnostics;
using System.IO;
using System.Net;
using System.Text.RegularExpressions;

namespace OwnWave
{
    static class Updater
    {
        // Repositorio donde se publican las versiones ("cuenta/OwnWave"). Vacio = sin actualizaciones.
        public const string Repo = "ShikoMT/OwnWave";

        public class Release { public string Version, Notes, Page; }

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
                if (rel.Version == "2.0.0") rel.Version = "0";  // la ultima para ScriptHook VI: anterior a la 1.0.0 de VISE
                return rel.Version.Length > 0 && !string.IsNullOrEmpty(rel.Page) ? rel : null;
            }
            catch { return null; }
        }

        public static void OpenPage(Release rel)
        {
            if (rel == null || string.IsNullOrEmpty(rel.Page)) return;
            try { Process.Start(rel.Page); } catch { }
        }
    }
}
