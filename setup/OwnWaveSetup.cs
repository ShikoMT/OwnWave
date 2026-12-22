// OwnWave Setup: instala OwnWave (mod de radio para GTA VI, plugin de VISE) y lo configura
// antes de entrar al juego: emisora de la rueda, radios con caratula, opciones y teclas.
// Se compila con el csc de .NET Framework 4 (viene con Windows): ver build.ps1.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

[assembly: AssemblyTitle("OwnWave Setup")]
[assembly: AssemblyDescription("Installer and configurator for OwnWave Custom Radio")]
[assembly: AssemblyCompany("OwnWave")]
[assembly: AssemblyProduct("OwnWave - Custom Radio for GTA VI")]
[assembly: AssemblyCopyright("Copyright (c) 2026 ShikoMT (GPL-3.0)")]
[assembly: AssemblyVersion("1.0.0.0")]
[assembly: AssemblyFileVersion("1.0.0.0")]

namespace OwnWave
{
    static class Theme
    {
        public static readonly Color Back = Color.FromArgb(14, 13, 22);
        public static readonly Color Side = Color.FromArgb(32, 29, 46);
        public static readonly Color Card = Color.FromArgb(27, 24, 40);
        public static readonly Color Field = Color.FromArgb(34, 31, 50);
        public static readonly Color Line = Color.FromArgb(62, 50, 96);
        public static readonly Color Text = Color.FromArgb(240, 240, 248);
        public static readonly Color Dim = Color.FromArgb(165, 162, 190);
        public static readonly Color Accent = Color.FromArgb(150, 90, 240);
        public static readonly Color Pink = Color.FromArgb(235, 70, 150);
        public static readonly Color Good = Color.FromArgb(90, 210, 150);
        public static readonly Color Bad = Color.FromArgb(255, 110, 120);
    }

    static class Ini
    {
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
        static extern int GetPrivateProfileString(string sec, string key, string def, StringBuilder buf, int size, string file);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
        static extern bool WritePrivateProfileString(string sec, string key, string val, string file);

        public static string Read(string file, string key, string def)
        {
            var sb = new StringBuilder(2048);
            GetPrivateProfileString("radio", key, def, sb, sb.Capacity, file);
            return sb.ToString().Trim();
        }
        public static int ReadInt(string file, string key, int def)
        {
            string v = Read(file, key, "");
            if (v.Length == 0) return def;
            try
            {
                if (v.StartsWith("0x", StringComparison.OrdinalIgnoreCase)) return Convert.ToInt32(v.Substring(2), 16);
                return int.Parse(v);
            }
            catch { return def; }
        }
        public static void Write(string file, string key, string val)
        {
            WritePrivateProfileString("radio", key, val, file);
        }
        // Archivo nuevo en UTF-16 (asi los nombres con acentos o emojis se guardan bien).
        public static void CreateUnicode(string file, string header)
        {
            File.WriteAllText(file, header + "\r\n[radio]\r\n", new UnicodeEncoding(false, true));
        }
    }

    static class Res
    {
        public static byte[] Get(string name)
        {
            using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream(name))
            {
                if (s == null) return null;
                var ms = new MemoryStream();
                s.CopyTo(ms);
                return ms.ToArray();
            }
        }
    }

    // El mod va en la carpeta "archivos\" junto a OwnWave Setup.exe.
    static class Payload
    {
        public static string Dir { get { return Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "archivos"); } }
        public static string PathOf(string name) { return Path.Combine(Dir, name); }
        public static byte[] Read(string name)
        {
            string p = PathOf(name);
            if (!File.Exists(p))
                throw new Exception(L.T("Falta el archivo 'archivos\\" + name + "' junto a OwnWave Setup.exe.\nExtraé todo el archivo .zip antes de abrir el instalador.",
                    "Missing file 'archivos\\" + name + "' next to OwnWave Setup.exe.\nExtract the entire .zip archive before running the installer."));
            return File.ReadAllBytes(p);
        }
    }

    static class Img
    {
        public static readonly string[] Exts = { ".jpg", ".jpeg", ".png", ".bmp" };
        public static string Filter = L.T("Imagenes (jpg, png)|*.jpg;*.jpeg;*.png;*.bmp", "Images (jpg, png)|*.jpg;*.jpeg;*.png;*.bmp");

        // Carga sin dejar el archivo bloqueado.
        public static Image Load(string path)
        {
            try
            {
                if (string.IsNullOrEmpty(path) || !File.Exists(path)) return null;
                using (var fs = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
                using (var img = Image.FromStream(fs))
                    return new Bitmap(img);
            }
            catch { return null; }
        }

        // Recorta el centro en cuadrado (igual que el mod) y lo escala.
        public static Bitmap Square(Image src, int size)
        {
            var bmp = new Bitmap(size, size);
            using (var g = Graphics.FromImage(bmp))
            {
                g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.Clear(Theme.Field);
                if (src != null)
                {
                    int side = Math.Min(src.Width, src.Height);
                    var from = new Rectangle((src.Width - side) / 2, (src.Height - side) / 2, side, side);
                    g.DrawImage(src, new Rectangle(0, 0, size, size), from, GraphicsUnit.Pixel);
                }
            }
            return bmp;
        }

        public static Bitmap Placeholder(int size, string text)
        {
            var bmp = new Bitmap(size, size);
            using (var g = Graphics.FromImage(bmp))
            {
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.TextRenderingHint = System.Drawing.Text.TextRenderingHint.AntiAliasGridFit;
                using (var br = new LinearGradientBrush(new Rectangle(0, 0, size, size), Color.FromArgb(70, 50, 130), Color.FromArgb(150, 50, 110), 45f))
                    g.FillRectangle(br, 0, 0, size, size);
                var sf = new StringFormat { Alignment = StringAlignment.Center, LineAlignment = StringAlignment.Center };
                using (var f = new Font("Segoe UI Semibold", size < 100 ? size / 2.2f : size / 7f, GraphicsUnit.Pixel))
                    g.DrawString(text, f, Brushes.White, new RectangleF(4, 4, size - 8, size - 8), sf);
            }
            return bmp;
        }
    }

    // ------------------------------------------------------------------ controles con estilo

    static class UI
    {
        public static Font Body = new Font("Segoe UI", 10f);
        public static Font Small = new Font("Segoe UI", 9f);
        public static Font H1 = new Font("Segoe UI Semibold", 18f);
        public static Font H2 = new Font("Segoe UI Semibold", 12f);

        public static Label Label(Control parent, string text, int x, int y, Font f, Color c, int w = 0)
        {
            var l = new Label { Text = text, Left = x, Top = y, Font = f, ForeColor = c, BackColor = Color.Transparent };
            if (w > 0) { l.AutoSize = false; l.Width = w; l.Height = (int)(f.GetHeight() * 1.0) + 6; l.MaximumSize = new Size(w, 0); l.AutoSize = true; }
            else l.AutoSize = true;
            parent.Controls.Add(l);
            return l;
        }
        public static Button Button(Control parent, string text, int x, int y, int w, bool primary, EventHandler click)
        {
            var b = new GlowButton { Text = text, Left = x, Top = y - 2, Width = w, Height = 42, Font = Body, Primary = primary, ForeColor = Color.White };
            if (click != null) b.Click += click;
            parent.Controls.Add(b);
            return b;
        }
        public static TextBox Text(Control parent, int x, int y, int w)
        {
            var f = new FieldBox(Body) { Left = x, Top = y - 3, Width = w };
            parent.Controls.Add(f);
            return f.Box;
        }
        public static CheckBox Check(Control parent, string text, int x, int y)
        {
            var c = new Toggle { Font = Body, Left = x, Top = y - 2, Text = text };
            parent.Controls.Add(c);
            return c;
        }
        public static RadioButton Radio(Control parent, string text, int x, int y)
        {
            var r = new Dot { Font = Body, Left = x, Top = y, Text = text };
            parent.Controls.Add(r);
            return r;
        }
        public static ComboBox Combo(Control parent, int x, int y, int w, string[] items)
        {
            var c = new DarkCombo { Left = x, Top = y - 3, Width = w, Font = Body };
            c.Items.AddRange(items);
            parent.Controls.Add(c);
            return c;
        }
        public static Panel Card(Control parent, int x, int y, int w, int h)
        {
            var p = new Glass { Left = x, Top = y, Width = w, Height = h };
            parent.Controls.Add(p);
            return p;
        }
    }

    class RoundPanel : Panel
    {
        public RoundPanel() { DoubleBuffered = true; }
        protected override void OnResize(EventArgs e)
        {
            base.OnResize(e);
            using (var p = new GraphicsPath())
            {
                int r = 14, d = r * 2;
                p.AddArc(0, 0, d, d, 180, 90); p.AddArc(Width - d - 1, 0, d, d, 270, 90);
                p.AddArc(Width - d - 1, Height - d - 1, d, d, 0, 90); p.AddArc(0, Height - d - 1, d, d, 90, 90);
                p.CloseFigure();
                Region = new Region(p);
            }
        }
    }

    // ------------------------------------------------------------------ instalacion

    class Install
    {
        public string Dir;  // carpeta de vodka / larp (donde esta vodka.exe o larp.exe)
        public string Plugins { get { return Path.Combine(Dir, "plugins"); } }  // los plugins de VISE
        public string OldPlugins { get { return Path.Combine(Dir, "shvi", "plugins"); } }  // versiones viejas de OwnWave (ScriptHook VI)
        public string IniPath { get { return Path.Combine(Plugins, "ownwave.ini"); } }
        public string Asi { get { return Path.Combine(Plugins, "OwnWave.asi"); } }

        public static readonly string[] Exes = { "vodka.exe", "larp.exe" };

        public static bool LooksLikeGame(string dir)
        {
            if (string.IsNullOrEmpty(dir) || !Directory.Exists(dir)) return false;
            if (Exes.Any(e => File.Exists(Path.Combine(dir, e)))) return true;
            try { return Directory.GetFiles(dir, "*.exe").Length > 0; } catch { return false; }  // otro port: cualquier carpeta con el .exe del juego
        }

        public const string VisePage = "https://github.com/letilav0/VISE";
        // VISE carga los .asi de plugins\. Lo instala el usuario (o el launcher), no OwnWave.
        public bool ViseOk { get { return File.Exists(Path.Combine(Dir, "vise_core.dll")) && File.Exists(Path.Combine(Dir, "xinput1_4.dll")); } }

        // "version.dll (OptiScaler)": el archivo y de que programa es, para los mensajes.
        public static string DescribeDll(string p)
        {
            try
            {
                var v = FileVersionInfo.GetVersionInfo(p);
                string n = !string.IsNullOrWhiteSpace(v.FileDescription) ? v.FileDescription : v.ProductName;
                return Path.GetFileName(p) + (string.IsNullOrWhiteSpace(n) ? "" : " (" + n.Trim() + ")");
            }
            catch { return Path.GetFileName(p); }
        }

        static string ReadShared(string p)
        {
            try { using (var fs = new FileStream(p, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)) using (var r = new StreamReader(fs)) return r.ReadToEnd(); }
            catch { return ""; }
        }

        // Que paso la ultima vez que se abrio el juego, segun el log de VISE: 1 bien, 0 sin datos, -1 problema.
        public int Diagnose(out string text)
        {
            string log = Path.Combine(Dir, "vise.log");
            if (!ViseOk) { text = L.T("Falta VISE: sin VISE el juego no carga OwnWave. Instalalo y volvé a mirar acá.", "VISE is missing: without it the game won't load OwnWave. Install it and check back here."); return -1; }
            if (!File.Exists(log)) { text = L.T("Todavía no se abrió el juego con VISE. Abrilo una vez y volvé a mirar acá.", "The game hasn't been launched with VISE yet. Launch it once and check back here."); return 0; }
            DateTime lt = File.GetLastWriteTime(log);
            if (lt < InstalledAt) { text = L.T("Desde que instalaste no se abrió el juego, o VISE no arrancó. Abrilo una vez y volvé a mirar acá.", "The game hasn't been launched since you installed, or VISE didn't start. Launch it once and check back here."); return 0; }
            string all = ReadShared(log);
            string when = " (" + lt.ToString("dd/MM HH:mm") + ")";
            if (all.Contains("ownwave: iniciado")) { text = L.T("La última vez que abriste el juego OwnWave arrancó bien", "Last time you launched the game OwnWave started fine") + when + "."; return 1; }
            if (all.IndexOf("loaded plugin 'ownwave.asi'", StringComparison.OrdinalIgnoreCase) >= 0) { text = L.T("OwnWave se cargó pero no llegó a iniciar", "OwnWave loaded but didn't start") + when + L.T(": entrá a la partida y esperá unos segundos.", ": get into the game and wait a few seconds."); return 0; }
            text = L.T("VISE arrancó pero no cargó OwnWave", "VISE started but didn't load OwnWave") + when + L.T(". Fijate que no esté apagado en Mods > VISE; si sigue igual, usá \"Copiar diagnóstico\".", ". Check it isn't disabled in Mods > VISE; if it keeps failing, use \"Copy diagnostics\"."); return -1;
        }
        // Copiar un archivo le deja la fecha del original: vale la mas nueva entre creado y modificado.
        DateTime InstalledAt { get { var c = File.GetCreationTime(Asi); var w = File.GetLastWriteTime(Asi); return c > w ? c : w; } }

        // Todo lo necesario para ver que pasa en otra PC: los .dll de la carpeta, y el final de los logs.
        public string DiagnosticText()
        {
            var sb = new StringBuilder();
            sb.AppendLine("OwnWave " + Program.Version + " - diagnóstico " + DateTime.Now.ToString("yyyy-MM-dd HH:mm"));
            sb.AppendLine("Carpeta: " + Dir);
            string d; int lvl = Diagnose(out d);
            sb.AppendLine("Estado: " + lvl + " " + d);
            sb.AppendLine("Instalado: " + Installed + "  Al día: " + UpToDate + "  VISE: " + ViseOk);
            sb.AppendLine("--- .dll y .asi");
            foreach (var dir in new[] { Dir, Plugins, OldPlugins })
                if (Directory.Exists(dir))
                    foreach (var f in Directory.GetFiles(dir).Where(x => x.EndsWith(".dll", StringComparison.OrdinalIgnoreCase) || x.EndsWith(".asi", StringComparison.OrdinalIgnoreCase)))
                        sb.AppendLine("  " + f.Substring(Dir.Length).TrimStart('\\') + "  " + new FileInfo(f).Length + "  " + File.GetLastWriteTime(f).ToString("yyyy-MM-dd HH:mm") + "  " + DescribeDll(f));
            foreach (var lg in new[] { Path.Combine(Dir, "vise.log"), Path.Combine(Plugins, "OwnWave_pantalla.log") })
            {
                sb.AppendLine("--- " + Path.GetFileName(lg) + (File.Exists(lg) ? " " + File.GetLastWriteTime(lg).ToString("yyyy-MM-dd HH:mm") : " (no existe)"));
                var lines = ReadShared(lg).Split('\n').Where(l => !l.Contains("LEONIDA_POS")).ToArray();
                foreach (var l in lines.Skip(Math.Max(0, lines.Length - 60))) sb.AppendLine(l.TrimEnd('\r'));
            }
            return sb.ToString();
        }

        public bool Installed { get { return File.Exists(Asi); } }
        public bool UpToDate
        {
            get
            {
                if (!Installed) return false;
                try
                {
                    string src = Payload.PathOf("ownwave.asi");
                    return File.Exists(src) && File.ReadAllBytes(Asi).SequenceEqual(File.ReadAllBytes(src));
                }
                catch { return false; }
            }
        }

        public static string GameRunning()
        {
            foreach (var n in new[] { "vodka", "larp" })
                if (Process.GetProcessesByName(n).Length > 0) return n + ".exe";
            return null;
        }

        public static string LauncherConfig = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "app.skuza.vodka", "launcher-config.json");
        // La carpeta del vodka.exe que abre el launcher: ahi carga VISE los mods, aunque el launcher este en otra. null si no se sabe.
        public static string LauncherDir()
        {
            var m = Regex.Match(ReadShared(LauncherConfig), "\"larpExe\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)+)\"");
            if (!m.Success) return null;
            try
            {
                string exe = Regex.Unescape(m.Groups[1].Value);
                return File.Exists(exe) ? Path.GetDirectoryName(exe) : null;
            }
            catch { return null; }
        }
        public static bool SameDir(string a, string b) { return string.Equals((a ?? "").TrimEnd('\\'), (b ?? "").TrimEnd('\\'), StringComparison.OrdinalIgnoreCase); }

        // Busca vodka.exe / larp.exe en los lugares de siempre (hasta 3 carpetas de profundidad).
        public static List<string> Detect()
        {
            var found = new List<string>();
            string launcher = LauncherDir();
            if (launcher != null) found.Add(launcher);
            var roots = new List<string>();
            string home = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
            roots.Add(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory));
            roots.Add(Path.Combine(home, "Downloads"));
            roots.Add(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments));
            roots.Add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Programs"));
            foreach (var d in DriveInfo.GetDrives())
            {
                try
                {
                    if (d.DriveType != DriveType.Fixed || !d.IsReady) continue;
                    roots.Add(Path.Combine(d.RootDirectory.FullName, "Games"));
                    roots.Add(d.RootDirectory.FullName);
                }
                catch { }
            }
            foreach (var r in roots.Distinct(StringComparer.OrdinalIgnoreCase))
                Walk(r, 0, found);
            // Primero la que usa el launcher, despues las que ya tienen VISE.
            return found.Distinct(StringComparer.OrdinalIgnoreCase).OrderBy(d => SameDir(d, launcher) ? 0 : new Install { Dir = d }.ViseOk ? 1 : 2).ToList();
        }
        static void Walk(string dir, int depth, List<string> found)
        {
            if (found.Count > 10 || !Directory.Exists(dir)) return;
            if (Exes.Any(e => File.Exists(Path.Combine(dir, e)))) { found.Add(dir); return; }  // solo vodka / larp: con cualquier .exe entraba hasta Descargas
            if (depth >= 3) return;
            string[] subs;
            try { subs = Directory.GetDirectories(dir); } catch { return; }
            foreach (var s in subs)
            {
                string n = Path.GetFileName(s).ToLowerInvariant();
                if (n == "windows" || n == "$recycle.bin" || n.StartsWith("program files") || n == "programdata" || n == "appdata" || n == "node_modules") continue;
                Walk(s, depth + 1, found);
            }
        }

        static void CopyIfDifferent(string dst, string payloadName)
        {
            string src = Payload.PathOf(payloadName);
            if (!File.Exists(src))
                throw new Exception(L.T("Falta el archivo 'archivos\\" + payloadName + "' junto a OwnWave Setup.exe.\nExtraé todo el archivo .zip antes de abrir el instalador.",
                    "Missing file 'archivos\\" + payloadName + "' next to OwnWave Setup.exe.\nExtract the entire .zip archive before running the installer."));
            if (File.Exists(dst) && File.ReadAllBytes(dst).SequenceEqual(File.ReadAllBytes(src))) return;
            File.Copy(src, dst, true);
        }

        public static string RadiosOverride; // solo la prueba interna
        public static string DefaultRadiosDir()
        {
            if (RadiosOverride != null) return RadiosOverride;
            return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyMusic), "OwnWave Radios");
        }

        // Instala o actualiza. Devuelve el texto para mostrar.
        public string DoInstall(IWin32Window owner)
        {
            var log = new StringBuilder();
            Directory.CreateDirectory(Plugins);
            bool wasInstalled = Installed;
            CopyIfDifferent(Asi, "ownwave.asi");
            log.AppendLine(wasInstalled ? L.T("OwnWave actualizado.", "OwnWave updated.") : L.T("OwnWave instalado.", "OwnWave installed."));
            MoveOldVersion(log);

            // Ajustes: se conservan si ya estaban.
            if (!File.Exists(IniPath))
            {
                File.WriteAllBytes(IniPath, Res.Get("ow.ini"));
                string radios = DefaultRadiosDir();
                Directory.CreateDirectory(radios);
                Ini.Write(IniPath, "carpeta_radios", radios);
                log.AppendLine(L.T("Carpeta de radios: ", "Radios folder: ") + radios);
            }
            Ini.Write(IniPath, "idioma", L.En ? "en" : "es");  // los textos del juego, en el idioma del programa
            // Portada de la rueda: si no hay ninguna, la de OwnWave.
            string portada = Ini.Read(IniPath, "portada_rueda", "ownwave_portada.jpg");
            if (portada.Length > 0)
            {
                string full = Path.IsPathRooted(portada) ? portada : Path.Combine(Plugins, portada);
                if (!File.Exists(Environment.ExpandEnvironmentVariables(full)))
                {
                    File.WriteAllBytes(Path.Combine(Plugins, "ownwave_portada.jpg"), Res.Get("ow.cover"));
                    Ini.Write(IniPath, "portada_rueda", "ownwave_portada.jpg");
                }
            }
            return log.ToString();
        }

        // OwnWave para ScriptHook VI (shvi\plugins): se pasan los ajustes y lo que bajo de YouTube, y se saca ese mod
        // para que no suenen dos. ScriptHook VI y los mods de otros no se tocan.
        void MoveOldVersion(StringBuilder log)
        {
            if (!Directory.Exists(OldPlugins)) return;
            bool had = false;
            foreach (var n in new[] { "ownwave.asi", "ownwave2.asi", "radio_custom.asi", "ownwave_salida.exe" })
            {
                string f = Path.Combine(OldPlugins, n);
                if (File.Exists(f)) { File.Delete(f); had = true; }
            }
            if (had) log.AppendLine(L.T("Se sacó la versión vieja de OwnWave.", "The old OwnWave version was removed."));
            if (File.Exists(IniPath)) return;
            string ini = new[] { "ownwave.ini", "radio_custom.ini" }.Select(n => Path.Combine(OldPlugins, n)).FirstOrDefault(File.Exists);
            if (ini == null) return;
            foreach (var f in Directory.GetFiles(OldPlugins, "ownwave_portada.*").Concat(Directory.GetFiles(OldPlugins, "ownwave_niveles.txt")))
            {
                string to = Path.Combine(Plugins, Path.GetFileName(f));
                if (!File.Exists(to)) File.Move(f, to);
            }
            string yt = Path.Combine(OldPlugins, "ownwave_youtube"), ytNew = Path.Combine(Plugins, "ownwave_youtube");
            if (Directory.Exists(yt) && !Directory.Exists(ytNew)) Directory.Move(yt, ytNew);
            File.Move(ini, IniPath);  // al final: si algo falla antes, el mod sigue usando la carpeta vieja
            log.AppendLine(L.T("Se pasaron tus ajustes de la versión vieja.", "Your settings from the old version were moved over."));
        }

        public string DoUninstall()
        {
            var log = new StringBuilder();
            if (File.Exists(Asi)) { File.Delete(Asi); log.AppendLine(L.T("OwnWave desinstalado (tus ajustes y radios quedan guardados).", "OwnWave uninstalled (your settings and radios are kept).")); }
            // yt-dlp, deno y los temas de YouTube que bajo el mod (se vuelven a bajar si se reinstala).
            string yt = Path.Combine(Plugins, "ownwave_youtube");
            try { if (Directory.Exists(yt)) { Directory.Delete(yt, true); log.AppendLine(L.T("Se borraron las herramientas y temas de YouTube que había bajado.", "Removed the YouTube tools and songs it had downloaded.")); } }
            catch { log.AppendLine(L.T("No se pudo borrar ownwave_youtube (¿el juego está abierto?).", "Couldn't delete ownwave_youtube (is the game open?).")); }
            return log.ToString();
        }
    }

    // ------------------------------------------------------------------ radios

    class RadioInfo
    {
        public string Folder;     // carpeta de la radio (dentro de la carpeta de radios)
        public string Name = "";
        public string Type = "local";   // local | spotify | youtube
        public string MusicDir = "";    // local: carpeta con la musica (vacio = la propia carpeta)
        public string Link = "";
        public string App = "spotify";  // spotify | youtube
        public string Browser = "";     // youtube: .exe del navegador donde se abre (vacio = el predeterminado)
        public bool LogoOnly;
        public string Logo;       // archivo de caratula actual (o null)
        public string NewLogo;    // imagen elegida para copiar al guardar
        public bool RemoveLogo;

        static readonly string[] LogoNames = { "logo.png", "logo.jpg", "logo.jpeg", "cover.png", "cover.jpg", "folder.jpg", "folder.png" };
        static readonly string[] AudioExt = { ".mp3", ".m4a", ".aac", ".wav", ".flac", ".wma" };

        public static string FindLogo(string dir)
        {
            foreach (var n in LogoNames)
                if (File.Exists(Path.Combine(dir, n))) return Path.Combine(dir, n);
            try
            {
                var imgs = Directory.GetFiles(dir).Where(f => Img.Exts.Contains(Path.GetExtension(f).ToLowerInvariant()) && Path.GetExtension(f).ToLowerInvariant() != ".bmp").ToArray();
                if (imgs.Length == 1) return imgs[0];
            }
            catch { }
            return null;
        }

        public static int CountAudio(string dir, bool recursive)
        {
            try
            {
                return Directory.EnumerateFiles(dir, "*.*", recursive ? SearchOption.AllDirectories : SearchOption.TopDirectoryOnly)
                    .Count(f => AudioExt.Contains(Path.GetExtension(f).ToLowerInvariant()));
            }
            catch { return 0; }
        }

        public static RadioInfo Load(string folder)
        {
            string ini = Path.Combine(folder, "radio.ini");
            var r = new RadioInfo { Folder = folder };
            r.Name = Ini.Read(ini, "nombre", Path.GetFileName(folder));
            string tipo = Ini.Read(ini, "tipo", "local").ToLowerInvariant();
            bool app = tipo == "app" || tipo == "youtube";
            r.App = Ini.Read(ini, "app", "spotify").ToLowerInvariant();
            r.Link = Ini.Read(ini, "playlist", "");
            r.Browser = Ini.Read(ini, "navegador", "");
            if (r.Browser.Length == 0 && (r.App == "chrome" || r.App == "msedge")) r.Browser = Browsers.ExeByStem(r.App);  // radios viejas
            if (r.App == "chrome" || r.App == "msedge") r.App = "youtube";
            r.MusicDir = Ini.Read(ini, "carpeta", "");
            r.LogoOnly = Ini.Read(ini, "caratula", "tema").ToLowerInvariant() == "radio";
            r.Type = !app ? "local" : (tipo != "youtube" && r.App.Contains("spotify") ? "spotify" : "youtube");
            r.Logo = FindLogo(folder);
            return r;
        }

        public string Describe()
        {
            if (Type == "spotify") return "Spotify" + (Link.Length > 0 ? " - playlist" : "");
            if (Type == "youtube") return "YouTube" + (Link.Length > 0 ? " - playlist" : "");
            string dir = MusicDir.Length > 0 ? MusicDir : Folder;
            int n = CountAudio(Environment.ExpandEnvironmentVariables(dir), true);
            return L.T("Música de la PC - ", "PC music - ") + n + (n == 1 ? L.T(" tema", " song") : L.T(" temas", " songs"));
        }

        public void Save()
        {
            Directory.CreateDirectory(Folder);
            string ini = Path.Combine(Folder, "radio.ini");
            Ini.CreateUnicode(ini, "; Radio de OwnWave (la arma OwnWave Setup; se puede editar a mano).");
            Ini.Write(ini, "nombre", Name);
            if (Type == "local")
            {
                Ini.Write(ini, "tipo", "local");
                if (MusicDir.Length > 0) Ini.Write(ini, "carpeta", MusicDir);
            }
            else if (Type == "youtube")
            {
                // La baja yt-dlp y suena en el mod, sin navegador.
                Ini.Write(ini, "tipo", "youtube");
                Ini.Write(ini, "playlist", Link);
            }
            else
            {
                Ini.Write(ini, "tipo", "app");
                Ini.Write(ini, "app", "spotify");
                Ini.Write(ini, "playlist", Link);
            }
            Ini.Write(ini, "caratula", LogoOnly ? "radio" : "tema");

            if (RemoveLogo || NewLogo != null)
                foreach (var n in new[] { "logo.png", "logo.jpg", "logo.jpeg" })
                {
                    string p = Path.Combine(Folder, n);
                    if (File.Exists(p) && !string.Equals(p, NewLogo, StringComparison.OrdinalIgnoreCase)) File.Delete(p);
                }
            if (NewLogo != null)
            {
                string ext = Path.GetExtension(NewLogo).ToLowerInvariant();
                if (ext == ".jpeg") ext = ".jpg";
                string dest = Path.Combine(Folder, "logo" + ext);
                if (ext == ".bmp")
                {
                    dest = Path.Combine(Folder, "logo.png");
                    using (var im = Img.Load(NewLogo)) im.Save(dest, System.Drawing.Imaging.ImageFormat.Png);
                }
                else if (!string.Equals(Path.GetFullPath(NewLogo), Path.GetFullPath(dest), StringComparison.OrdinalIgnoreCase))
                    File.Copy(NewLogo, dest, true);
                Logo = dest;
            }
            else if (RemoveLogo) Logo = FindLogo(Folder);
            NewLogo = null; RemoveLogo = false;
        }

        public static string SafeFolderName(string name)
        {
            var bad = Path.GetInvalidFileNameChars();
            var s = new string(name.Select(c => bad.Contains(c) ? '_' : c).ToArray()).Trim().TrimEnd('.');
            return s.Length == 0 ? "Radio" : s;
        }
    }

    // Navegadores instalados (los que Windows registra) y cual es el predeterminado.
    static class Browsers
    {
        public class Item { public string Name, Exe; }
        static List<Item> cache;

        static string ExeOfCommand(string cmd)
        {
            if (string.IsNullOrEmpty(cmd)) return null;
            cmd = cmd.Trim();
            string exe = cmd.StartsWith("\"") ? cmd.Substring(1, Math.Max(0, cmd.IndexOf('"', 1) - 1)) : cmd.Split(' ')[0];
            return File.Exists(exe) ? exe : null;
        }

        public static List<Item> Installed()
        {
            if (cache != null) return cache;
            var list = new List<Item>();
            var roots = new[] {
                Microsoft.Win32.Registry.CurrentUser.OpenSubKey(@"SOFTWARE\Clients\StartMenuInternet"),
                Microsoft.Win32.Registry.LocalMachine.OpenSubKey(@"SOFTWARE\Clients\StartMenuInternet"),
                Microsoft.Win32.Registry.LocalMachine.OpenSubKey(@"SOFTWARE\WOW6432Node\Clients\StartMenuInternet") };
            foreach (var root in roots)
            {
                if (root == null) continue;
                using (root)
                    foreach (var sub in root.GetSubKeyNames())
                    {
                        if (sub.ToUpperInvariant() == "IEXPLORE.EXE") continue;
                        using (var k = root.OpenSubKey(sub))
                        using (var c = root.OpenSubKey(sub + @"\shell\open\command"))
                        {
                            string exe = ExeOfCommand(c == null ? null : c.GetValue("") as string);
                            if (exe == null || list.Any(i => string.Equals(i.Exe, exe, StringComparison.OrdinalIgnoreCase))) continue;
                            string name = (k == null ? null : k.GetValue("") as string) ?? sub;
                            if (name.EndsWith(" Stable")) name = name.Substring(0, name.Length - 7);
                            list.Add(new Item { Name = name, Exe = exe });
                        }
                    }
            }
            cache = list.OrderBy(i => i.Name).ToList();
            return cache;
        }

        // El .exe del navegador predeterminado (para https), o null.
        public static string DefaultExe()
        {
            foreach (var key in new[] { @"Software\Microsoft\Windows\Shell\Associations\UrlAssociations\https\UserChoiceLatest\ProgId",
                                        @"Software\Microsoft\Windows\Shell\Associations\UrlAssociations\https\UserChoice" })
                using (var k = Microsoft.Win32.Registry.CurrentUser.OpenSubKey(key))
                {
                    string prog = k == null ? null : k.GetValue("ProgId") as string;
                    if (string.IsNullOrEmpty(prog)) continue;
                    using (var c = Microsoft.Win32.Registry.ClassesRoot.OpenSubKey(prog + @"\shell\open\command"))
                    {
                        string exe = ExeOfCommand(c == null ? null : c.GetValue("") as string);
                        if (exe != null) return exe;
                    }
                }
            return null;
        }

        public static string DefaultName()
        {
            string exe = DefaultExe();
            if (exe == null) return null;
            var it = Installed().FirstOrDefault(i => string.Equals(i.Exe, exe, StringComparison.OrdinalIgnoreCase));
            return it != null ? it.Name : Path.GetFileNameWithoutExtension(exe);
        }

        // Un navegador por el nombre de su .exe ("chrome", "msedge"), para las radios viejas.
        public static string ExeByStem(string stem)
        {
            var it = Installed().FirstOrDefault(i => string.Equals(Path.GetFileNameWithoutExtension(i.Exe), stem, StringComparison.OrdinalIgnoreCase));
            return it == null ? "" : it.Exe;
        }
    }

    // Los carteles del programa con el mismo diseno que las ventanas (en vez de los de Windows).
    class Msg : MicaForm
    {
        const int W = 460, TextX = 78, IconSize = 38;
        readonly int iconTop;
        readonly string glyph;
        readonly Color tint;

        public Msg(string text, string title, MessageBoxButtons buttons, MessageBoxIcon icon)
        {
            bool ask = buttons == MessageBoxButtons.YesNo;
            glyph = ask ? "\uE9CE" : icon == MessageBoxIcon.Warning ? "\uE7BA" : "\uE946";
            tint = icon == MessageBoxIcon.Warning ? Theme.Bad : Theme.Accent;
            Text = title; Font = UI.Body; ForeColor = Theme.Text;
            FormBorderStyle = FormBorderStyle.FixedDialog; MaximizeBox = false; MinimizeBox = false; ShowInTaskbar = false;
            StartPosition = FormStartPosition.CenterParent; AutoScaleMode = AutoScaleMode.Dpi;

            // Icono y texto centrados entre si, y el bloque entre la barra de titulo y los botones.
            const int top = 48;
            var body = UI.Label(this, text, TextX, top, UI.Body, Theme.Text, W - TextX - 26);
            int block = Math.Max(body.PreferredHeight, IconSize);
            body.Top = top + (block - body.PreferredHeight) / 2;
            iconTop = top + (block - IconSize) / 2;
            int y = top + block + 22;
            var ok = UI.Button(this, ask ? L.T("Sí", "Yes") : L.T("Aceptar", "OK"), ask ? W - 254 : W - 134, y, 112, true, null);
            ok.DialogResult = ask ? DialogResult.Yes : DialogResult.OK;
            AcceptButton = ok; CancelButton = ok;
            if (ask)
            {
                var no = UI.Button(this, "No", W - 134, y, 112, false, null);
                no.DialogResult = DialogResult.No;
                CancelButton = no;
            }
            Size = new Size(W, y + 60);
            Controls.Add(new TitleBar(this, false, false) { Title = title });
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            base.OnPaint(e);
            Brand.Smooth(e.Graphics);
            var r = new Rectangle(24, iconTop, IconSize, IconSize);
            using (var br = new SolidBrush(Brand.A(tint, 60))) e.Graphics.FillEllipse(br, r);
            TextRenderer.DrawText(e.Graphics, glyph, Glyphs.Font, r, Theme.Text, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.SingleLine | TextFormatFlags.NoPadding);
        }
        public static DialogResult Show(IWin32Window owner, string text, string title, MessageBoxButtons buttons = MessageBoxButtons.OK, MessageBoxIcon icon = MessageBoxIcon.None)
        {
            using (var d = new Msg(text, title, buttons, icon)) return d.ShowDialog(owner);
        }
    }

    class RadioDialog : MicaForm
    {
        readonly RadioInfo r;
        TextBox name, music, link;
        RadioButton tLocal, tSpot, tYt;
        ComboBox ytWhere;
        Label ytWhereLbl;
        PictureBox pic;
        CheckBox logoOnly;
        Panel localPanel, linkPanel;
        Label linkHelp, picHelp;

        public RadioDialog(RadioInfo radio, bool isNew)
        {
            r = radio;
            Text = isNew ? L.T("Nueva radio", "New radio") : L.T("Editar radio", "Edit radio");
            Font = UI.Body; ForeColor = Theme.Text;
            FormBorderStyle = FormBorderStyle.FixedDialog; MaximizeBox = false; MinimizeBox = false;
            StartPosition = FormStartPosition.CenterParent; AutoScaleMode = AutoScaleMode.Dpi;
            Size = new Size(790, 560); ShowInTaskbar = false;

            UI.Label(this, L.T("Nombre de la radio", "Radio name"), 24, 20, UI.H2, Theme.Text);
            name = UI.Text(this, 24, 52, 440); name.Text = r.Name;

            UI.Label(this, L.T("De dónde sale la música", "Where the music comes from"), 24, 96, UI.H2, Theme.Text);
            tLocal = UI.Radio(this, L.T("Música de mi PC (mp3, m4a, flac...)", "Music on my PC (mp3, m4a, flac...)"), 24, 128);
            tSpot = UI.Radio(this, L.T("Playlist de Spotify", "Spotify playlist"), 24, 156);
            tYt = UI.Radio(this, L.T("Playlist de YouTube / YouTube Music", "YouTube / YouTube Music playlist"), 24, 184);

            localPanel = new Clear { Left = 24, Top = 222, Width = 460, Height = 150 };
            Controls.Add(localPanel);
            UI.Label(localPanel, L.T("Carpeta con la música", "Music folder"), 0, 0, UI.Body, Theme.Dim);
            music = UI.Text(localPanel, 0, 26, 340);
            music.Text = r.MusicDir;
            UI.Button(localPanel, L.T("Buscar...", "Browse..."), 350, 22, 100, false, (s, e) => PickMusic());
            UI.Label(localPanel, L.T("La música queda donde está: no se copia ni se mueve.\nTambién entran los temas de las subcarpetas.", "Your music stays where it is: nothing is copied or moved.\nSongs in subfolders are included too."), 0, 64, UI.Small, Theme.Dim);

            linkPanel = new Clear { Left = 24, Top = 222, Width = 460, Height = 150 };
            Controls.Add(linkPanel);
            UI.Label(linkPanel, L.T("Enlace de la playlist", "Playlist link"), 0, 0, UI.Body, Theme.Dim);
            link = UI.Text(linkPanel, 0, 26, 450); link.Text = r.Link;
            linkHelp = UI.Label(linkPanel, "", 0, 60, UI.Small, Theme.Dim, 450);
            ytWhereLbl = UI.Label(linkPanel, L.T("Se abre en", "Opens in"), 0, 104, UI.Body, Theme.Dim);
            ytWhere = UI.Combo(linkPanel, 90, 100, 300, new string[0]);
            FillWhere(r.Browser);
            ytWhere.SelectedIndexChanged += (s, e) => WhereChanged();

            UI.Label(this, L.T("Carátula", "Cover"), 520, 20, UI.H2, Theme.Text);
            pic = new PictureBox { Left = 520, Top = 52, Width = 210, Height = 210, SizeMode = PictureBoxSizeMode.StretchImage, BackColor = Theme.Field, Cursor = Cursors.Hand };
            pic.Click += (s, e) => PickLogo();
            Controls.Add(pic);
            UI.Button(this, L.T("Elegir imagen...", "Choose image..."), 520, 272, 130, false, (s, e) => PickLogo());
            UI.Button(this, L.T("Quitar", "Remove"), 656, 272, 74, false, (s, e) => { r.NewLogo = null; r.RemoveLogo = true; ShowPic(null); });
            picHelp = UI.Label(this, L.T("Aparece en pantalla al elegir la radio. Mejor cuadrada.", "Shown on screen when you pick the radio. Square works best."), 520, 316, UI.Small, Theme.Dim, 215);
            logoOnly = UI.Check(this, L.T("Mostrar siempre esta\ncaratula (no la de cada tema)", "Always show this cover\n(not each song's artwork)"), 520, 372);
            logoOnly.Checked = r.LogoOnly;

            var ok = UI.Button(this, L.T("Guardar", "Save"), 520, 462, 105, true, (s, e) => Accept());
            var cancel = UI.Button(this, L.T("Cancelar", "Cancel"), 631, 462, 99, false, (s, e) => { DialogResult = DialogResult.Cancel; });
            AcceptButton = ok; CancelButton = cancel;
            // barra de titulo propia arriba: todo lo demas baja
            foreach (Control c in Controls) c.Top += 36;
            Height += 36;
            var bar = new TitleBar(this, false, false) { Title = Text };
            Controls.Add(bar);

            if (r.Type == "spotify") tSpot.Checked = true; else if (r.Type == "youtube") tYt.Checked = true; else tLocal.Checked = true;
            EventHandler upd = (s, e) => UpdateType();
            tLocal.CheckedChanged += upd; tSpot.CheckedChanged += upd; tYt.CheckedChanged += upd;
            UpdateType();
            ShowPic(r.Logo);
        }

        // "Se abre en": el predeterminado, los navegadores instalados, una app elegida a mano (.exe) y "Otra app...".
        readonly List<string> whereExe = new List<string>();
        int whereLast;
        void FillWhere(string selected)
        {
            whereExe.Clear();
            ytWhere.Items.Clear();
            string def = Browsers.DefaultName();
            ytWhere.Items.Add(def != null ? L.T("Predeterminado (", "Default (") + def + ")" : L.T("Navegador predeterminado", "Default browser"));
            whereExe.Add("");
            foreach (var b in Browsers.Installed()) { ytWhere.Items.Add(b.Name); whereExe.Add(b.Exe); }
            if (!string.IsNullOrEmpty(selected) && !whereExe.Any(x => string.Equals(x, selected, StringComparison.OrdinalIgnoreCase)))
            {
                string n = "";
                try { n = FileVersionInfo.GetVersionInfo(selected).FileDescription; } catch { }
                ytWhere.Items.Add(string.IsNullOrWhiteSpace(n) ? Path.GetFileNameWithoutExtension(selected) : n.Trim());
                whereExe.Add(selected);
            }
            ytWhere.Items.Add(L.T("Otra app (elegir .exe)...", "Other app (choose .exe)..."));
            whereExe.Add(null);
            int i = whereExe.FindIndex(x => x != null && string.Equals(x, selected ?? "", StringComparison.OrdinalIgnoreCase));
            whereLast = Math.Max(0, i);
            ytWhere.SelectedIndex = whereLast;
        }
        void WhereChanged()
        {
            int i = ytWhere.SelectedIndex;
            if (i < 0 || whereExe[i] != null) { whereLast = Math.Max(0, i); return; }
            using (var d = new OpenFileDialog { Title = L.T("Elegí el .exe de tu app de YouTube Music", "Choose your YouTube Music app's .exe"), Filter = L.T("Programas (*.exe)|*.exe", "Programs (*.exe)|*.exe") })
            {
                if (d.ShowDialog(this) == DialogResult.OK) { string f = d.FileName; BeginInvoke(new Action(() => FillWhere(f))); }
                else BeginInvoke(new Action(() => ytWhere.SelectedIndex = whereLast));
            }
        }
        string WhereExe() { int i = ytWhere.SelectedIndex; return i >= 0 && whereExe[i] != null ? whereExe[i] : ""; }

        void UpdateType()
        {
            localPanel.Visible = tLocal.Checked;
            linkPanel.Visible = !tLocal.Checked;
            bool yt = tYt.Checked;
            ytWhere.Visible = false;  // YouTube ya no se abre en un navegador: lo baja el mod
            ytWhereLbl.Visible = false;
            linkHelp.Text = yt
                ? L.T("En YouTube o YouTube Music: abrí la playlist > Compartir > Copiar enlace. Tiene que ser pública o no listada. Suena sin abrir el navegador: el mod baja los temas solo (la primera vez baja yt-dlp, unos 70 MB).", "In YouTube or YouTube Music: open the playlist > Share > Copy link. It must be public or unlisted. It plays without opening a browser: the mod downloads the songs itself (the first time it downloads yt-dlp, about 70 MB).")
                : L.T("En Spotify: clic derecho en la playlist > Compartir > Copiar enlace. Al subir al auto con esta radio, la playlist se abre sola.", "In Spotify: right-click the playlist > Share > Copy link. When you get in a car with this radio, the playlist opens by itself.");
            picHelp.Text = tLocal.Checked
                ? L.T("Aparece en pantalla al elegir la radio. Mejor cuadrada.", "Shown on screen when you pick the radio. Square works best.")
                : L.T("Aparece al elegir la radio. Si no pones ninguna, el mod baja sola la de la playlist.", "Shown when you pick the radio. If you don't set one, the mod downloads the playlist's cover.");
        }

        void ShowPic(string path)
        {
            var old = pic.Image;
            using (var src = Img.Load(path))
                pic.Image = src != null ? Img.Square(src, 210) : Img.Placeholder(210, L.T("Sin carátula\n(clic para elegir)", "No cover\n(click to choose)"));
            if (old != null) old.Dispose();
        }

        void PickMusic()
        {
            using (var d = new FolderBrowserDialog { Description = L.T("Elegí la carpeta con la música de esta radio", "Choose the folder with this radio's music"), ShowNewFolderButton = false })
            {
                if (music.Text.Length > 0 && Directory.Exists(music.Text)) d.SelectedPath = music.Text;
                if (d.ShowDialog(this) == DialogResult.OK)
                {
                    music.Text = d.SelectedPath;
                    if (name.Text.Trim().Length == 0) name.Text = Path.GetFileName(d.SelectedPath);
                }
            }
        }

        void PickLogo()
        {
            using (var d = new OpenFileDialog { Title = L.T("Carátula de la radio", "Radio cover"), Filter = Img.Filter })
                if (d.ShowDialog(this) == DialogResult.OK)
                {
                    using (var test = Img.Load(d.FileName))
                        if (test == null) { Msg.Show(this, L.T("No se pudo abrir esa imagen.", "That image could not be opened."), "OwnWave"); return; }
                    r.NewLogo = d.FileName; r.RemoveLogo = false;
                    ShowPic(d.FileName);
                }
        }

        void Accept()
        {
            string n = name.Text.Trim();
            if (n.Length == 0) { Msg.Show(this, L.T("Ponele un nombre a la radio.", "Give the radio a name."), "OwnWave"); return; }
            if (tLocal.Checked)
            {
                string m = music.Text.Trim();
                string where = m.Length > 0 ? Environment.ExpandEnvironmentVariables(m) : r.Folder;
                if (m.Length > 0 && !Directory.Exists(where)) { Msg.Show(this, L.T("Esa carpeta de música no existe.", "That music folder does not exist."), "OwnWave"); return; }
                if (m.Length == 0 && (r.Folder == null || !Directory.Exists(r.Folder) || RadioInfo.CountAudio(r.Folder, true) == 0))
                { Msg.Show(this, L.T("Elegí la carpeta donde está la música.", "Choose the folder where the music is."), "OwnWave"); return; }
                if (RadioInfo.CountAudio(where, true) == 0)
                { Msg.Show(this, L.T("En esa carpeta no hay música (mp3, m4a, aac, wav, flac o wma).\nSin música, la radio no aparece en el juego.", "There is no music in that folder (mp3, m4a, aac, wav, flac or wma).\nWithout music, the radio won't show up in the game."), "OwnWave"); return; }
                r.Type = "local"; r.MusicDir = m;
            }
            else
            {
                string l = link.Text.Trim();
                bool yt = tYt.Checked;
                if (l.Length == 0) { Msg.Show(this, L.T("Pegá el enlace de la playlist.", "Paste the playlist link."), "OwnWave"); return; }
                if (l.Length > 0 && !(yt ? (l.Contains("youtube.com") || l.Contains("youtu.be")) : l.Contains("spotify")))
                {
                    if (Msg.Show(this, yt ? L.T("Ese enlace no parece de YouTube. ¿Guardarlo igual?", "That link doesn't look like YouTube. Save it anyway?") : L.T("Ese enlace no parece de Spotify. ¿Guardarlo igual?", "That link doesn't look like Spotify. Save it anyway?"),
                        "OwnWave", MessageBoxButtons.YesNo) != DialogResult.Yes) return;
                }
                r.Type = yt ? "youtube" : "spotify";
                r.Link = l;
                r.App = yt ? "youtube" : "spotify";
                r.Browser = "";
            }
            r.Name = n;
            r.LogoOnly = logoOnly.Checked;
            DialogResult = DialogResult.OK;
        }
    }

    // ------------------------------------------------------------------ ventana principal

    class MainForm : MicaForm
    {
        Install inst;
        readonly string settingsFile;
        Panel side, content;
        readonly List<NavItem> navButtons = new List<NavItem>();
        int currentPage = -1;
        readonly List<Panel> pages = new List<Panel>();
        Label status;

        // Instalar
        TextBox gameDir;
        Label installState, installLog, diagState;
        Button installBtn, uninstallBtn;
        // Rueda
        TextBox wheelName;
        PictureBox wheelPic;
        CheckBox wheelOn;
        string wheelNewLogo;
        // Radios
        TextBox radiosDir;
        ListView radioList;
        ImageList radioImages;
        // Opciones
        Slider volume;
        Label volumeLbl;
        CheckBox shuffle, repeat, showCard, cardImage, cardPinned;
        ComboBox cardStyle, cardPos, cardSize;
        Stepper cardSecs;
        Button viseBtn;
        // Teclas
        readonly ComboBox[] keyCombos = new ComboBox[11];

        static readonly string[] KeyNames = { L.T("Ninguna", "None"), "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
            "Num 0", "Num 1", "Num 2", "Num 3", "Num 4", "Num 5", "Num 6", "Num 7", "Num 8", "Num 9", "Num *", "Num +", "Num -", "Num /", "Num .",
            "Insert", L.T("Supr", "Delete"), L.T("Inicio", "Home"), L.T("Fin", "End"), L.T("RePag", "PgUp"), L.T("AvPag", "PgDn") };
        static readonly int[] KeyCodes = { 0, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x7B,
            0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x6D, 0x6F, 0x6E, 0x2D, 0x2E, 0x24, 0x23, 0x21, 0x22 };
        static readonly string[] BindIni = { "tecla_menu", "tecla_radio_siguiente", "tecla_radio_anterior", "tecla_siguiente",
            "tecla_anterior", "tecla_volumen_menos", "tecla_volumen_mas", "tecla_reproductor", "tecla_pausa", "tecla_repetir", "tecla_aleatorio" };
        static readonly string[] BindLabel = { L.T("Abrir el menú", "Open the menu"), L.T("Radio siguiente", "Next radio"), L.T("Radio anterior", "Previous radio"), L.T("Tema siguiente", "Next song"),
            L.T("Tema anterior", "Previous song"), L.T("Bajar volumen", "Volume down"), L.T("Subir volumen", "Volume up"), L.T("Reproductor fijo", "Pinned player"), L.T("Play / pausa", "Play / pause"), L.T("Repetir", "Repeat"), L.T("Aleatorio", "Shuffle") };
        static readonly int[] BindDefault = { 0x6F, 0x66, 0x64, 0x63, 0x61, 0x6D, 0x6B, 0x68, 0x65, 0x67, 0x69 };

        public MainForm()
        {
            Text = "OwnWave Setup - Custom Radio for GTA VI";
            Font = UI.Body; ForeColor = Theme.Text;
            AutoScaleMode = AutoScaleMode.Dpi;
            FormBorderStyle = FormBorderStyle.FixedSingle; MaximizeBox = false;
            Size = new Size(1040, 716);
            StartPosition = FormStartPosition.CenterScreen;
            try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch { }

            string appData = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "OwnWave");
            Directory.CreateDirectory(appData);
            settingsFile = Path.Combine(appData, "setup.ini");

            side = new Clear { Dock = DockStyle.Left, Width = SideOpen };
            side.Paint += (s, e) => PaintSide(e.Graphics);
            content = new Clear { Dock = DockStyle.Fill };
            var bar = new TitleBar(this, true, false);
            Controls.Add(content); Controls.Add(bar); Controls.Add(side);
            Window.Draggable(side, this, false);
            side.Resize += (s, e) => LayoutSide();
            content.Resize += (s, e) => CenterPages();
            var ver = UI.Label(content, "v" + Program.Version, 0, 0, UI.Small, Theme.Dim);
            Action placeVer = () => { ver.Left = content.ClientSize.Width - ver.Width - 16; ver.Top = content.ClientSize.Height - ver.Height - 10; ver.BringToFront(); };
            content.Resize += (s, e) => placeVer();
            Shown += (s, e) => placeVer();
            Shown += (s, e) => StartUpdateCheck();
            Activated += (s, e) => ShowDiagnosis();
            placeVer();
            transition = new PageTransition { Visible = false, Dock = DockStyle.Fill };
            content.Controls.Add(transition);

            menuBtn = new NavItem { Glyph = Glyphs.Menu, Left = 10, Top = 24, Width = 48, Height = 42 };
            menuBtn.Click += (s, e) => ToggleSide();
            side.Controls.Add(menuBtn);
            sideWave = new WaveView { Left = 59, Top = 6, Width = 74, Height = 28, Flow = 1.6f };  // onda arriba, nombre y subnombre abajo
            side.Controls.Add(sideWave);
            titleLbl = UI.Label(side, "OwnWave", 66, 32, UI.H2, Theme.Text);
            subLbl = UI.Label(side, "CUSTOM RADIO", 67, 56, new Font("Segoe UI", 8f), Theme.Dim);

            string[] names = { L.T("Instalar", "Install"), L.T("Emisora en la rueda", "Radio wheel station"), L.T("Mis radios", "My radios"), L.T("Opciones", "Options"), L.T("Teclas", "Keys") };
            string[] glyphs = { Glyphs.Install, Glyphs.Wheel, Glyphs.Radios, Glyphs.Options, Glyphs.Keys };
            for (int i = 0; i < names.Length; i++)
            {
                int idx = i;
                var b = new NavItem { Text = names[i], Glyph = glyphs[i], Height = 42, Font = UI.Body };
                b.Click += (s, e) => ShowPage(idx);
                side.Controls.Add(b);
                navButtons.Add(b);
                var p = new Clear { Left = 0, Top = 0, Width = 820, Height = 680, Visible = false };
                content.Controls.Add(p);
                pages.Add(p);
            }
            saveBtn = UI.Button(side, L.T("Guardar cambios", "Save changes"), 18, 600, 184, true, (s, e) => SaveAll(true));
            ((GlowButton)saveBtn).Glyph = Glyphs.Save;
            updateBtn = UI.Button(side, L.T("Actualizar", "Update"), 18, 550, 184, false, (s, e) => RunUpdate());
            ((GlowButton)updateBtn).Glyph = "\uE777";
            updateTip.SetToolTip(updateBtn, L.T("Buscar una versión nueva", "Check for a new version"));
            if (CoffeeUrl.Length > 0)
            {
                coffeeBtn = UI.Button(side, L.T("Invitame un café", "Buy me a coffee"), 18, 550, 184, false, (s, e) => { try { Process.Start(CoffeeUrl); } catch { } });
                ((GlowButton)coffeeBtn).Glyph = "\uEC32";
                new ToolTip().SetToolTip(coffeeBtn, coffeeBtn.Text);
            }
            status = UI.Label(side, "", 18, 560, UI.Small, Theme.Dim, 184);
            sideW = sideTarget = SideOpen;
            LayoutSide();
            anim.Tick += (s, e) => Animate();
            if (Program.TestGame == null) { sideW = sideTarget = SideClosed; side.Width = SideClosed; LayoutSide(); }  // siempre arranca con el panel cerrado

            BuildInstall(pages[0]);
            BuildWheel(pages[1]);
            BuildRadios(pages[2]);
            BuildOptions(pages[3]);
            BuildKeys(pages[4]);

            string saved = Program.TestGame ?? ReadSetting("carpeta_juego");
            if (Install.LooksLikeGame(saved)) gameDir.Text = saved;
            else
            {
                var found = Install.Detect();
                if (found.Count > 0) gameDir.Text = found[0];
            }
            SetGameDir(gameDir.Text);
            ShowPage(inst != null && File.Exists(inst.IniPath) ? 2 : 0);
        }

        // ---------------- panel lateral (plegable) y transiciones
        const int SideOpen = 220, SideClosed = 68, NavTop = 88, NavStep = 48;
        NavItem menuBtn;
        Label titleLbl, subLbl;
        WaveView sideWave;
        // Pagina para invitar un cafe (Cafecito, Ko-fi...). Vacio = el boton no aparece.
        const string CoffeeUrl = "https://ko-fi.com/O4E22CKP3T";
        Button saveBtn, coffeeBtn;
        PageTransition transition;
        readonly Timer anim = new Timer { Interval = 15 };
        float sideW, sideTarget, indY = -1, indTarget;

        void PaintSide(Graphics g)
        {
            Brand.Smooth(g);
            using (var veil = new SolidBrush(Color.FromArgb(70, 0, 0, 0))) g.FillRectangle(veil, side.ClientRectangle);
            using (var line = new Pen(Color.FromArgb(22, 255, 255, 255))) g.DrawLine(line, side.Width - 1, 0, side.Width - 1, side.Height);
            if (indY < 0) return;
            // la marca del item elegido: se desliza de un item a otro
            var r = new RectangleF(10.5f, indY + 0.5f, side.Width - 21.5f, 41);
            using (var p = Brand.Round(r, 10))
            {
                using (var fill = new SolidBrush(Color.FromArgb(24, 255, 255, 255))) g.FillPath(fill, p);
                using (var pen = new Pen(Color.FromArgb(26, 255, 255, 255))) g.DrawPath(pen, p);
            }
            var bar = new RectangleF(14, indY + 11, 4, 20);
            using (var p = Brand.Round(bar, 2))
            using (var br = new LinearGradientBrush(new RectangleF(bar.X, bar.Y - 1, bar.Width, bar.Height + 2), Brand.Pink, Brand.Blue, 90f))
                g.FillPath(br, p);
        }

        void LayoutSide()
        {
            if (saveBtn == null) return;
            int w = side.Width;
            bool open = w > 150;
            titleLbl.Visible = subLbl.Visible = sideWave.Visible = open;
            // onda, nombre y subnombre centrados entre si, en el espacio a la derecha del boton de menu
            int cx = w / 2 + 5;
            sideWave.Left = cx - sideWave.Width / 2;
            titleLbl.Left = cx - titleLbl.Width / 2;
            subLbl.Left = cx - subLbl.Width / 2;
            status.Visible = open;
            for (int i = 0; i < navButtons.Count; i++)
            {
                navButtons[i].SetBounds(10, NavTop + i * NavStep, w - 20, 42);
                navButtons[i].Invalidate();
            }
            saveBtn.SetBounds(open ? 16 : 10, side.Height - 80, w - (open ? 32 : 20), 44);
            // De abajo para arriba: guardar, actualizar, cafe y el estado.
            int top = saveBtn.Top;
            foreach (var b in new[] { updateBtn, coffeeBtn })
                if (b != null) { top -= 50; b.SetBounds(saveBtn.Left, top, saveBtn.Width, 44); }
            status.SetBounds(18, top - 38, w - 36, status.Height);
        }

        void ToggleSide()
        {
            sideTarget = sideTarget > (SideOpen + SideClosed) / 2 ? SideClosed : SideOpen;
            anim.Start();
        }

        void Animate()
        {
            bool busy = false;
            if (Math.Abs(sideTarget - sideW) > 0.5f)
            {
                sideW += (sideTarget - sideW) * 0.22f;
                if (Math.Abs(sideTarget - sideW) <= 0.5f) sideW = sideTarget;
                WaveView.Hold(80);
                side.Width = (int)Math.Round(sideW);
                LayoutSide();
                busy = true;
            }
            if (Math.Abs(indTarget - indY) > 0.3f)
            {
                indY += (indTarget - indY) * 0.2f;
                if (Math.Abs(indTarget - indY) <= 0.3f) indY = indTarget;
                busy = true;
            }
            side.Invalidate(true);
            if (!busy) anim.Stop();
        }

        void CenterPages()
        {
            int x = Math.Max(0, (content.Width - 820) / 2);
            foreach (var p in pages) p.Left = x;
        }

        // Foto de lo que se ve en el area de contenido (para la transicion).
        Bitmap CaptureContent()
        {
            using (var full = new Bitmap(Width, Height))
            {
                DrawToBitmap(full, new Rectangle(0, 0, Width, Height));
                var origin = PointToScreen(content.Location);
                int ox = origin.X - Left, oy = origin.Y - Top;
                var crop = new Bitmap(content.Width, content.Height);
                using (var g = Graphics.FromImage(crop))
                    g.DrawImage(full, new Rectangle(0, 0, crop.Width, crop.Height), new Rectangle(ox, oy, crop.Width, crop.Height), GraphicsUnit.Pixel);
                return crop;
            }
        }

        static Image LoadResImage(string name)
        {
            var b = Res.Get(name);
            if (b == null) return null;
            using (var ms = new MemoryStream(b)) using (var im = Image.FromStream(ms)) return new Bitmap(im);
        }

        string ReadSetting(string key)
        {
            var sb = new StringBuilder(1024);
            GetPrivateProfileString("setup", key, "", sb, 1024, settingsFile);
            return sb.ToString();
        }
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
        static extern int GetPrivateProfileString(string sec, string key, string def, StringBuilder buf, int size, string file);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
        static extern bool WritePrivateProfileString(string sec, string key, string val, string file);

        void ShowPage(int i)
        {
            bool ready = inst != null && File.Exists(inst.IniPath);
            if (i > 0 && !ready)
            {
                Msg.Show(this, L.T("Primero instalá OwnWave (en la sección Instalar).", "Install OwnWave first (in the Install section)."), "OwnWave", MessageBoxButtons.OK, MessageBoxIcon.Information);
                i = 0;
            }
            for (int k = 0; k < pages.Count; k++) navButtons[k].Selected = k == i;
            indTarget = NavTop + i * NavStep;
            if (indY < 0 || !Visible) indY = indTarget;
            anim.Start();
            if (i == currentPage) return;
            bool animate = currentPage >= 0 && Visible && IsHandleCreated && content.Width > 0;
            Bitmap before = animate ? CaptureContent() : null;
            int dir = i > currentPage ? 1 : -1;
            for (int k = 0; k < pages.Count; k++) pages[k].Visible = k == i;
            currentPage = i;
            if (animate) transition.Run(before, CaptureContent(), dir);
        }

        // ---------------- actualizaciones (GitHub)
        Updater.Release update;
        Button updateBtn;
        readonly ToolTip updateTip = new ToolTip();

        void StartUpdateCheck()
        {
            if (Program.TestGame != null) return;
            if (Program.JustUpdated)
            {
                Program.JustUpdated = false;
                // el Setup nuevo ya esta: poner tambien el mod nuevo en el juego
                if (inst != null && inst.Installed && !inst.UpToDate && Install.GameRunning() == null)
                {
                    ShowPage(0);
                    DoInstall();
                }
                Status(L.T("Actualizado a la versión ", "Updated to version ") + Program.Version, true);
            }
            CheckUpdate(false);
        }

        // asked: lo pidio el usuario, asi que se le dice tambien si no hay nada nuevo o si no hay internet.
        void CheckUpdate(bool asked)
        {
            updateBtn.Enabled = !asked;
            new System.Threading.Thread(() =>
            {
                var rel = Updater.Latest();
                bool newer = rel != null && Updater.Compare(rel.Version, Program.Version) > 0;
                try
                {
                    BeginInvoke(new Action(() =>
                    {
                        updateBtn.Enabled = true;
                        if (newer) OfferUpdate(rel);
                        if (!asked) return;
                        if (newer) Updater.OpenPage(rel);
                        else if (rel != null) Msg.Show(this, L.T("Ya tenés la última versión de OwnWave (v", "You have the latest version of OwnWave (v") + Program.Version + ").", "OwnWave");
                        else Msg.Show(this, L.T("No se pudo buscar. Fijate si tenés internet y probá de nuevo en un rato.", "Couldn't check. Make sure you're online and try again in a while."), "OwnWave", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                    }));
                }
                catch { }
            }) { IsBackground = true }.Start();
        }

        // Hay version nueva: se prende el puntito y el boton lleva a la descarga.
        void OfferUpdate(Updater.Release rel)
        {
            update = rel;
            ((GlowButton)updateBtn).Dot = true;
            updateTip.SetToolTip(updateBtn, L.T("Hay una versión nueva: ", "New version available: ") + "v" + rel.Version);
        }

        void RunUpdate()
        {
            if (update != null) Updater.OpenPage(update); else CheckUpdate(true);
        }

        void Status(string s, bool good)
        {
            status.Text = s;
            status.ForeColor = good ? Theme.Good : Theme.Bad;
        }

        // ---------------- Instalar
        void BuildInstall(Panel p)
        {
            var hero = UI.Card(p, 36, 24, 750, 128);
            hero.Controls.Add(new WaveView { Left = 18, Top = 18, Width = 230, Height = 92 });
            UI.Label(hero, "OwnWave", 268, 22, new Font("Segoe UI Semibold", 22f), Theme.Text);
            UI.Label(hero, "CUSTOM RADIO FOR GTA VI", 272, 64, UI.Small, Theme.Dim);
            UI.Label(hero, L.T("Tu emisora en la rueda de radio: tu música local, Spotify o YouTube Music.", "Your station on the radio wheel: local music, Spotify or YouTube."), 272, 90, UI.Body, Theme.Text, 470);

            var c = UI.Card(p, 36, 168, 750, 172);
            UI.Label(c, L.T("Carpeta del juego", "Game folder"), 22, 18, UI.H2, Theme.Text);
            UI.Label(c, L.T("La carpeta donde está el .exe con el que abrís el juego. Si tu versión tiene una carpeta bin, elegí esa.", "The folder with the .exe you launch the game with. If your version has a bin folder, choose that one."), 22, 46, UI.Small, Theme.Dim);
            gameDir = UI.Text(c, 22, 78, 480);
            gameDir.Leave += (s, e) => SetGameDir(gameDir.Text);
            UI.Button(c, L.T("Buscar...", "Browse..."), 512, 74, 100, false, (s, e) => PickGameDir());
            UI.Button(c, L.T("Detectar", "Detect"), 618, 74, 108, false, (s, e) => DetectGame());
            installState = UI.Label(c, "", 22, 124, UI.Body, Theme.Dim, 700);
            diagState = UI.Label(c, "", 22, 146, UI.Small, Theme.Dim, 700);

            installBtn = UI.Button(p, L.T("Instalar", "Install"), 36, 360, 200, true, (s, e) => DoInstall());
            uninstallBtn = UI.Button(p, L.T("Desinstalar", "Uninstall"), 246, 360, 140, false, (s, e) => DoUninstall());
            UI.Button(p, L.T("Abrir carpeta", "Open folder"), 396, 360, 140, false, (s, e) => { if (inst != null) Process.Start("explorer.exe", "\"" + inst.Dir + "\""); });
            UI.Button(p, L.T("Copiar diagnóstico", "Copy diagnostics"), 546, 360, 180, false, (s, e) => CopyDiagnostics());

            installLog = UI.Label(p, "", 38, 406, UI.Body, Theme.Text, 740);

            var req = UI.Card(p, 36, 512, 750, 128);
            viseBtn = UI.Button(req, L.T("Descargar VISE", "Download VISE"), 560, 46, 168, true, (s, e) => { try { Process.Start(Install.VisePage); } catch { } });
            UI.Label(req, L.T("Qué hace falta", "Requirements"), 22, 14, UI.H2, Theme.Text);
            UI.Label(req, L.T("- GTA VI en PC (modo historia).\n", "- GTA VI on PC (story mode).\n") +
                          L.T("- Un teclado con pad numérico (las teclas se pueden cambiar en Teclas).\n", "- A keyboard with a numpad (keys can be changed in Keys).\n") +
                          L.T("- VISE, el cargador de mods. En vodka se instala desde Mods > VISE.", "- VISE, the mod loader. On vodka, install it from Mods > VISE."), 22, 42, UI.Body, Theme.Dim, 700);
        }

        void PickGameDir()
        {
            using (var d = new FolderBrowserDialog { Description = L.T("Elegí la carpeta desde donde abrís el juego", "Choose the folder you launch the game from"), ShowNewFolderButton = false })
            {
                if (Directory.Exists(gameDir.Text)) d.SelectedPath = gameDir.Text;
                if (d.ShowDialog(this) == DialogResult.OK) { gameDir.Text = d.SelectedPath; SetGameDir(d.SelectedPath); }
            }
        }

        void DetectGame()
        {
            Cursor = Cursors.WaitCursor;
            var found = Install.Detect();
            Cursor = Cursors.Default;
            if (found.Count == 0) { Msg.Show(this, L.T("No encontré el juego. Elegí la carpeta con Buscar...", "Couldn't find the game. Choose the folder with Browse..."), "OwnWave"); return; }
            gameDir.Text = found[0];
            SetGameDir(found[0]);
            if (found.Count > 1) Msg.Show(this, L.T("Encontré varias:\n\n", "Found several:\n\n") + string.Join("\n", found) + L.T("\n\nPuse la primera. Si es otra, elegila con Buscar...", "\n\nI picked the first one. If it's another, choose it with Browse..."), "OwnWave");
        }

        void SetGameDir(string dir)
        {
            dir = (dir ?? "").Trim().Trim('"');
            if (dir.Length > 0 && File.Exists(dir)) dir = Path.GetDirectoryName(dir);
            // Versiones con el .exe dentro de "bin": si eligieron la carpeta de arriba, se usa bin.
            if (dir.Length > 0 && !Install.LooksLikeGame(dir) && Install.LooksLikeGame(Path.Combine(dir, "bin")))
            {
                dir = Path.Combine(dir, "bin");
                if (gameDir != null && gameDir.Text != dir) gameDir.Text = dir;
            }
            bool ok = Install.LooksLikeGame(dir);
            inst = ok ? new Install { Dir = dir } : null;
            if (ok && Program.TestGame == null) WritePrivateProfileString("setup", "carpeta_juego", dir, settingsFile);
            if (!ok)
            {
                installState.Text = dir.Length == 0 ? L.T("Elegí la carpeta del juego.", "Choose the game folder.") : L.T("En esa carpeta no hay ningún .exe para abrir el juego.", "That folder has no .exe to launch the game.");
                installState.ForeColor = Theme.Bad;
                installBtn.Enabled = false; uninstallBtn.Enabled = false;
                return;
            }
            installBtn.Enabled = true;
            uninstallBtn.Enabled = inst.Installed;
            if (!inst.Installed) { installState.Text = L.T("OwnWave no está instalado ahí todavía.", "OwnWave isn't installed there yet."); installState.ForeColor = Theme.Dim; installBtn.Text = L.T("Instalar", "Install"); }
            else if (inst.UpToDate) { installState.Text = L.T("OwnWave está instalado y al día.", "OwnWave is installed and up to date."); installState.ForeColor = Theme.Good; installBtn.Text = L.T("Reinstalar", "Reinstall"); }
            else { installState.Text = L.T("OwnWave está instalado, pero esta es una versión más nueva.", "OwnWave is installed, but this is a newer version."); installState.ForeColor = Theme.Accent; installBtn.Text = L.T("Actualizar", "Update"); }
            ShowDiagnosis();
            if (File.Exists(inst.IniPath)) LoadAll();
        }
        void ShowDiagnosis()
        {
            if (diagState == null) return;
            // Siempre lleva al repo de VISE; se destaca cuando falta.
            bool noVise = inst != null && !inst.ViseOk;
            viseBtn.Text = noVise ? L.T("Descargar VISE", "Download VISE") : L.T("VISE en GitHub", "VISE on GitHub");
            ((GlowButton)viseBtn).Primary = noVise;
            viseBtn.Invalidate();
            string used = Program.TestGame == null && inst != null ? Install.LauncherDir() : null;
            if (used != null && !Install.SameDir(used, inst.Dir))
            {
                diagState.Text = L.T("El launcher abre el juego desde otra carpeta: ", "The launcher runs the game from another folder: ") + used + L.T(". Tocá Detectar.", ". Click Detect.");
                diagState.ForeColor = Theme.Bad;
                return;
            }
            if (inst == null || (!inst.Installed && inst.ViseOk)) { diagState.Text = ""; return; }

            string t;
            int lvl = inst.Diagnose(out t);
            diagState.Text = t;
            diagState.ForeColor = lvl > 0 ? Theme.Good : lvl < 0 ? Theme.Bad : Theme.Dim;
            if (!inst.ViseOk && inst.Installed) { installState.Text = L.T("OwnWave está instalado, pero falta VISE.", "OwnWave is installed, but VISE is missing."); installState.ForeColor = Theme.Bad; }
        }

        void CopyDiagnostics()
        {
            if (inst == null) { Msg.Show(this, L.T("Elegí primero la carpeta del juego.", "Choose the game folder first."), "OwnWave"); return; }
            try { Clipboard.SetText(inst.DiagnosticText()); } catch { }
            Msg.Show(this, L.T("Listo: el diagnóstico quedó copiado. Pegalo (Ctrl+V) en un mensaje para quien te ayuda.", "Done: the diagnostics were copied. Paste them (Ctrl+V) in a message to whoever helps you."), "OwnWave", MessageBoxButtons.OK, MessageBoxIcon.Information);
        }

        bool CheckGameClosed()
        {
            string running = Install.GameRunning();
            if (running == null) return true;
            Msg.Show(this, L.T("El juego está abierto (", "The game is running (") + running + L.T("). Cerralo y volvé a probar.", "). Close it and try again."), "OwnWave", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return false;
        }

        void DoInstall()
        {
            if (inst == null || !CheckGameClosed()) return;
            try
            {
                string log = inst.DoInstall(this);
                installLog.Text = log + L.T("Listo. Ahora armá tus radios en \"Mis radios\".", "Done. Now set up your radios in \"My radios\".");
                installLog.ForeColor = Theme.Good;
                SetGameDir(inst.Dir);
                Status(L.T("Instalado", "Installed"), true);
            }
            catch (UnauthorizedAccessException)
            {
                installLog.Text = L.T("Windows no dejó escribir en esa carpeta. Abrí OwnWave Setup como administrador (clic derecho > Ejecutar como administrador).", "Windows didn't allow writing to that folder. Run OwnWave Setup as administrator (right-click > Run as administrator).");
                installLog.ForeColor = Theme.Bad;
            }
            catch (Exception ex)
            {
                installLog.Text = L.T("No se pudo instalar: ", "Couldn't install: ") + ex.Message;
                installLog.ForeColor = Theme.Bad;
            }
        }

        void DoUninstall()
        {
            if (inst == null || !CheckGameClosed()) return;
            if (Msg.Show(this, L.T("¿Desinstalar OwnWave?\n\nTus radios y ajustes quedan guardados. Los temas que bajó de YouTube se borran (se vuelven a bajar si lo reinstalás).", "Uninstall OwnWave?\n\nYour radios and settings are kept. Songs downloaded from YouTube are deleted (they download again if you reinstall)."),
                "OwnWave", MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
            try
            {
                installLog.Text = inst.DoUninstall();
                installLog.ForeColor = Theme.Text;
                SetGameDir(inst.Dir);
            }
            catch (Exception ex) { installLog.Text = L.T("No se pudo desinstalar: ", "Couldn't uninstall: ") + ex.Message; installLog.ForeColor = Theme.Bad; }
        }

        // ---------------- Emisora en la rueda
        void BuildWheel(Panel p)
        {
            UI.Label(p, L.T("Emisora en la rueda", "Radio wheel station"), 36, 28, UI.H1, Theme.Text);
            UI.Label(p, L.T("Así se ve tu emisora en la rueda de radio del juego.", "This is how your station looks on the game's radio wheel."), 38, 70, UI.Body, Theme.Dim);

            var c = UI.Card(p, 36, 112, 750, 380);
            wheelPic = new PictureBox { Left = 26, Top = 26, Width = 256, Height = 256, SizeMode = PictureBoxSizeMode.StretchImage, Cursor = Cursors.Hand, BackColor = Theme.Field };
            wheelPic.Click += (s, e) => PickWheelLogo();
            c.Controls.Add(wheelPic);
            UI.Button(c, L.T("Cambiar portada...", "Change cover..."), 23, 296, 148, false, (s, e) => PickWheelLogo());
            UI.Button(c, L.T("La de OwnWave", "OwnWave's"), 172, 296, 114, false, (s, e) => UseDefaultWheelLogo());

            UI.Label(c, L.T("Nombre en la rueda", "Name on the wheel"), 316, 26, UI.H2, Theme.Text);
            wheelName = UI.Text(c, 316, 58, 400);
            UI.Label(c, L.T("Vacio = se ve el nombre de la radio que estas escuchando.", "Empty = shows the name of the radio you're listening to."), 316, 92, UI.Small, Theme.Dim, 400);
            UI.Label(c, L.T("Portada", "Cover"), 316, 136, UI.H2, Theme.Text);
            UI.Label(c, L.T("Cualquier imagen jpg o png. Si no es cuadrada, se recorta el centro (como en la vista previa).", "Any jpg or png image. If it isn't square, the center is cropped (as in the preview)."), 316, 166, UI.Small, Theme.Dim, 400);
            wheelOn = UI.Check(c, L.T("Agregar la emisora a la rueda del juego", "Add the station to the game's radio wheel"), 316, 230);
            UI.Label(c, L.T("Si lo apagás, la música suena en el lugar de \"radio apagada\".", "If you turn this off, the music plays in the \"radio off\" slot."), 336, 258, UI.Small, Theme.Dim, 380);
        }

        void ShowWheelPic(string path)
        {
            var old = wheelPic.Image;
            using (var src = Img.Load(path))
                wheelPic.Image = src != null ? Img.Square(src, 256) : Img.Placeholder(256, L.T("Logo del juego\n(clic para elegir)", "Game logo\n(click to choose)"));
            if (old != null) old.Dispose();
        }

        void PickWheelLogo()
        {
            using (var d = new OpenFileDialog { Title = L.T("Portada de la emisora", "Station cover"), Filter = Img.Filter })
                if (d.ShowDialog(this) == DialogResult.OK)
                {
                    using (var test = Img.Load(d.FileName))
                        if (test == null) { Msg.Show(this, L.T("No se pudo abrir esa imagen.", "That image could not be opened."), "OwnWave"); return; }
                    wheelNewLogo = d.FileName;
                    ShowWheelPic(d.FileName);
                    Status(L.T("Sin guardar", "Unsaved"), false);
                }
        }

        void UseDefaultWheelLogo()
        {
            string tmp = Path.Combine(Path.GetTempPath(), "ownwave_portada_default.jpg");
            File.WriteAllBytes(tmp, Res.Get("ow.cover"));
            wheelNewLogo = tmp;
            ShowWheelPic(tmp);
            Status(L.T("Sin guardar", "Unsaved"), false);
        }

        // ---------------- Mis radios
        void BuildRadios(Panel p)
        {
            UI.Label(p, L.T("Mis radios", "My radios"), 36, 28, UI.H1, Theme.Text);
            UI.Label(p, L.T("Cada radio es tu música de la PC o una playlist de Spotify / YouTube Music. En el juego se cambia con Num 4 y Num 6.", "Each radio is music from your PC or a Spotify / YouTube Music playlist. In game, switch with Num 4 and Num 6."), 38, 70, UI.Body, Theme.Dim, 750);

            UI.Label(p, L.T("Carpeta de radios", "Radios folder"), 38, 112, UI.Body, Theme.Dim);
            radiosDir = UI.Text(p, 38, 136, 520);
            radiosDir.ReadOnly = true;
            radiosDir.TabStop = false;
            UI.Button(p, L.T("Cambiar...", "Change..."), 568, 132, 100, false, (s, e) => PickRadiosDir());
            UI.Button(p, L.T("Abrir", "Open"), 674, 132, 110, false, (s, e) => { string d = RadiosRoot(); if (Directory.Exists(d)) Process.Start("explorer.exe", "\"" + d + "\""); });

            radioImages = new ImageList { ImageSize = new Size(56, 56), ColorDepth = ColorDepth.Depth32Bit };
            radioList = new ListView
            {
                Left = 38, Top = 184, Width = 746, Height = 370, View = View.Details, FullRowSelect = true, MultiSelect = false,
                HeaderStyle = ColumnHeaderStyle.Nonclickable, SmallImageList = radioImages, BackColor = Theme.Card, ForeColor = Theme.Text,
                BorderStyle = BorderStyle.None, Font = new Font("Segoe UI", 11f)
            };
            radioList.Columns.Add("Radio", 330);
            radioList.Columns.Add(L.T("Música", "Music"), 390);
            radioList.OwnerDraw = true;
            radioList.DrawColumnHeader += (s, e) =>
            {
                using (var bg = new SolidBrush(Theme.Side)) e.Graphics.FillRectangle(bg, e.Bounds);
                TextRenderer.DrawText(e.Graphics, e.Header.Text, UI.Small, new Rectangle(e.Bounds.X + 8, e.Bounds.Y, e.Bounds.Width - 8, e.Bounds.Height), Theme.Dim, TextFormatFlags.VerticalCenter | TextFormatFlags.Left);
            };
            radioList.DrawItem += (s, e) => { };
            radioList.DrawSubItem += (s, e) =>
            {
                bool sel = e.Item.Selected;
                using (var bg = new SolidBrush(sel ? Theme.Line : Theme.Card)) e.Graphics.FillRectangle(bg, e.Bounds);
                int x = e.Bounds.X + 8;
                if (e.ColumnIndex == 0 && e.Item.ImageIndex >= 0)
                {
                    e.Graphics.DrawImage(radioImages.Images[e.Item.ImageIndex], e.Bounds.X + 6, e.Bounds.Y + (e.Bounds.Height - 56) / 2, 56, 56);
                    x = e.Bounds.X + 74;
                }
                TextRenderer.DrawText(e.Graphics, e.SubItem.Text, e.ColumnIndex == 0 ? UI.H2 : UI.Body, new Rectangle(x, e.Bounds.Y, e.Bounds.Right - x, e.Bounds.Height), e.ColumnIndex == 0 ? Theme.Text : Theme.Dim, TextFormatFlags.VerticalCenter | TextFormatFlags.Left | TextFormatFlags.EndEllipsis);
            };
            radioList.DoubleClick += (s, e) => EditRadio();
            p.Controls.Add(radioList);

            UI.Button(p, L.T("+  Nueva radio", "+  New radio"), 38, 570, 160, true, (s, e) => NewRadio());
            UI.Button(p, L.T("Editar", "Edit"), 208, 570, 110, false, (s, e) => EditRadio());
            UI.Button(p, L.T("Quitar", "Remove"), 328, 570, 110, false, (s, e) => RemoveRadio());
        }

        string RadiosRoot()
        {
            return Environment.ExpandEnvironmentVariables(radiosDir.Text.Trim());
        }

        void PickRadiosDir()
        {
            using (var d = new FolderBrowserDialog { Description = L.T("Carpeta donde se guardan las radios de OwnWave", "Folder where OwnWave keeps your radios") })
            {
                if (Directory.Exists(RadiosRoot())) d.SelectedPath = RadiosRoot();
                if (d.ShowDialog(this) == DialogResult.OK)
                {
                    radiosDir.Text = d.SelectedPath;
                    Ini.Write(inst.IniPath, "carpeta_radios", d.SelectedPath);
                    RefreshRadios();
                    Status(L.T("Guardado", "Saved"), true);
                }
            }
        }

        void RefreshRadios()
        {
            radioList.BeginUpdate();
            radioList.Items.Clear();
            foreach (Image im in radioImages.Images) im.Dispose();
            radioImages.Images.Clear();
            string root = RadiosRoot();
            if (root.Length > 0 && Directory.Exists(root))
            {
                var dirs = Directory.GetDirectories(root).OrderBy(d => d, StringComparer.OrdinalIgnoreCase);
                foreach (var d in dirs)
                {
                    var r = RadioInfo.Load(d);
                    bool hasIni = File.Exists(Path.Combine(d, "radio.ini"));
                    if (r.Type == "local" && RadioInfo.CountAudio(r.MusicDir.Length > 0 ? Environment.ExpandEnvironmentVariables(r.MusicDir) : d, true) == 0 && !hasIni) continue;
                    using (var src = Img.Load(r.Logo))
                        radioImages.Images.Add(src != null ? Img.Square(src, 56) : Img.Placeholder(56, r.Name.Length > 0 ? r.Name.Substring(0, 1).ToUpper() : "?"));
                    var it = new ListViewItem(r.Name, radioImages.Images.Count - 1) { Tag = r };
                    it.SubItems.Add(r.Describe());
                    radioList.Items.Add(it);
                }
            }
            radioList.Columns[1].Width = radioList.ClientSize.Width - radioList.Columns[0].Width;
            radioList.EndUpdate();
        }

        void NewRadio()
        {
            string root = RadiosRoot();
            if (root.Length == 0) { Msg.Show(this, L.T("Primero elegí la carpeta de radios.", "Choose the radios folder first."), "OwnWave"); return; }
            Directory.CreateDirectory(root);
            var r = new RadioInfo();
            using (var dlg = new RadioDialog(r, true))
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                string folder = Path.Combine(root, RadioInfo.SafeFolderName(r.Name));
                int n = 2;
                while (Directory.Exists(folder)) folder = Path.Combine(root, RadioInfo.SafeFolderName(r.Name) + " " + n++);
                r.Folder = folder;
                try { r.Save(); Status(L.T("Radio creada", "Radio created"), true); }
                catch (Exception ex) { Msg.Show(this, L.T("No se pudo guardar la radio: ", "Couldn't save the radio: ") + ex.Message, "OwnWave"); }
                RefreshRadios();
            }
        }

        RadioInfo Selected()
        {
            if (radioList.SelectedItems.Count == 0) { Msg.Show(this, L.T("Elegí una radio de la lista.", "Choose a radio from the list."), "OwnWave"); return null; }
            return (RadioInfo)radioList.SelectedItems[0].Tag;
        }

        void EditRadio()
        {
            var r = Selected();
            if (r == null) return;
            using (var dlg = new RadioDialog(r, false))
            {
                if (dlg.ShowDialog(this) != DialogResult.OK) return;
                try { r.Save(); Status(L.T("Radio guardada", "Radio saved"), true); }
                catch (Exception ex) { Msg.Show(this, L.T("No se pudo guardar la radio: ", "Couldn't save the radio: ") + ex.Message, "OwnWave"); }
                RefreshRadios();
            }
        }

        void RemoveRadio()
        {
            var r = Selected();
            if (r == null) return;
            int own = RadioInfo.CountAudio(r.Folder, true);
            string msg = own > 0
                ? L.T("¿Quitar la radio \"", "Remove the radio \"") + r.Name + L.T("\"?\n\nEsa carpeta tiene ", "\"?\n\nThat folder has ") + own + L.T(" temas adentro, así que la carpeta va a la Papelera de reciclaje (de ahí se puede recuperar).", " songs inside, so the folder goes to the Recycle Bin (you can restore it from there).")
                : L.T("¿Quitar la radio \"", "Remove the radio \"") + r.Name + L.T("\"?\n\nTu música no se toca: solo se quita la radio (va a la Papelera de reciclaje).", "\"?\n\nYour music isn't touched: only the radio is removed (it goes to the Recycle Bin).");
            if (Msg.Show(this, msg, "OwnWave", MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
            try
            {
                Microsoft.VisualBasic.FileIO.FileSystem.DeleteDirectory(r.Folder,
                    Microsoft.VisualBasic.FileIO.UIOption.OnlyErrorDialogs, Microsoft.VisualBasic.FileIO.RecycleOption.SendToRecycleBin);
                Status(L.T("Radio quitada", "Radio removed"), true);
            }
            catch (Exception ex) { Msg.Show(this, L.T("No se pudo quitar: ", "Couldn't remove: ") + ex.Message, "OwnWave"); }
            RefreshRadios();
        }

        // ---------------- Opciones
        void BuildOptions(Panel p)
        {
            UI.Label(p, L.T("Opciones", "Options"), 36, 28, UI.H1, Theme.Text);
            UI.Label(p, L.T("También se cambian en el juego, en el menú (Num /).", "You can also change these in game, in the menu (Num /)."), 38, 70, UI.Body, Theme.Dim);

            var a = UI.Card(p, 36, 110, 368, 300);
            UI.Label(a, L.T("Música", "Music"), 22, 18, UI.H2, Theme.Text);
            UI.Label(a, L.T("Volumen", "Volume"), 22, 56, UI.Body, Theme.Dim);
            volume = new Slider { Left = 16, Top = 78, Width = 262, Height = 32, Minimum = 0, Maximum = 100 };
            a.Controls.Add(volume);
            volumeLbl = UI.Label(a, "50", 290, 84, UI.H2, Theme.Text);
            volume.ValueChanged += (s, e) => volumeLbl.Text = volume.Value.ToString();
            shuffle = UI.Check(a, L.T("Orden aleatorio", "Shuffle"), 22, 178);
            repeat = UI.Check(a, L.T("Repetir el tema", "Repeat song"), 22, 208);
            UI.Label(a, L.T("El volumen vale para todas las radios.\n50 = igual de fuerte que las radios del juego.", "The volume applies to every radio.\n50 = as loud as the game's own radios."), 22, 122, UI.Small, Theme.Dim, 320);

            var b = UI.Card(p, 418, 110, 368, 300);
            UI.Label(b, L.T("Tarjeta en pantalla", "On-screen card"), 22, 18, UI.H2, Theme.Text);
            showCard = UI.Check(b, L.T("Mostrar la tarjeta al cambiar de tema", "Show the card when the song changes"), 22, 54);
            cardImage = UI.Check(b, L.T("Con la carátula", "With the cover"), 22, 84);
            cardPinned = UI.Check(b, L.T("Reproductor fijo en pantalla", "Pinned player on screen"), 22, 114);
            UI.Label(b, L.T("Estilo", "Style"), 22, 152, UI.Body, Theme.Dim);
            cardStyle = UI.Combo(b, 130, 148, 210, new[] { L.T("Vidrio (Mica)", "Glass (Mica)"), "Spotify" });
            UI.Label(b, L.T("Posición", "Position"), 22, 188, UI.Body, Theme.Dim);
            cardPos = UI.Combo(b, 130, 184, 210, new[] { L.T("Arriba a la izquierda", "Top left"), L.T("Arriba a la derecha", "Top right"), L.T("Abajo a la izquierda", "Bottom left"), L.T("Abajo a la derecha", "Bottom right") });
            UI.Label(b, L.T("Tamaño", "Size"), 22, 224, UI.Body, Theme.Dim);
            cardSize = UI.Combo(b, 130, 220, 210, new[] { L.T("Chica", "Small"), L.T("Mediana", "Medium"), L.T("Grande", "Large") });
            UI.Label(b, L.T("Segundos", "Seconds"), 22, 260, UI.Body, Theme.Dim);
            cardSecs = new Stepper { Left = 130, Top = 252, Width = 120, Minimum = 2, Maximum = 30, Font = UI.Body };
            b.Controls.Add(cardSecs);

            var lc = UI.Card(p, 36, 428, 368, 104);
            UI.Label(lc, "Idioma / Language", 22, 16, UI.H2, Theme.Text);
            var lang = UI.Combo(lc, 22, 54, 320, new[] { "Español", "English" });
            lang.SelectedIndex = L.En ? 1 : 0;
            lang.SelectedIndexChanged += (s, e) =>
            {
                bool en = lang.SelectedIndex == 1;
                if (en == L.En) return;
                WritePrivateProfileString("setup", "idioma", en ? "en" : "es", settingsFile);
                if (inst != null && File.Exists(inst.IniPath)) Ini.Write(inst.IniPath, "idioma", en ? "en" : "es");
                if (status.Text == L.T("Sin guardar", "Unsaved")) SaveAll(false);
                Application.Restart();
            };

        }

        // ---------------- Teclas
        void BuildKeys(Panel p)
        {
            UI.Label(p, L.T("Teclas", "Keys"), 36, 28, UI.H1, Theme.Text);
            UI.Label(p, L.T("Por defecto todo está en el pad numérico (con Bloq Num prendido).", "By default everything is on the numpad (with Num Lock on)."), 38, 70, UI.Body, Theme.Dim);
            var c = UI.Card(p, 36, 110, 750, 420);
            for (int i = 0; i < 11; i++)
            {
                int col = i / 6, row = i % 6;
                int x = 26 + col * 370, y = 26 + row * 62;
                UI.Label(c, BindLabel[i], x, y + 4, UI.Body, Theme.Text);
                keyCombos[i] = UI.Combo(c, x + 170, y, 160, KeyNames);
            }
            UI.Button(p, L.T("Volver a las de fábrica", "Restore defaults"), 36, 548, 210, false, (s, e) =>
            {
                for (int i = 0; i < 11; i++) keyCombos[i].SelectedIndex = Array.IndexOf(KeyCodes, BindDefault[i]);
                Status(L.T("Sin guardar", "Unsaved"), false);
            });
        }

        // ---------------- cargar / guardar
        void LoadAll()
        {
            string f = inst.IniPath;
            loading = true;
            wheelName.Text = Ini.Read(f, "nombre_rueda", "OwnWave");
            wheelOn.Checked = Ini.ReadInt(f, "emisora_en_rueda", 1) != 0;
            wheelNewLogo = null;
            ShowWheelPic(WheelLogoPath());

            radiosDir.Text = Ini.Read(f, "carpeta_radios", "");
            RefreshRadios();

            volume.Value = Math.Max(0, Math.Min(100, Ini.ReadInt(f, "volumen_radio", 50)));
            shuffle.Checked = Ini.ReadInt(f, "aleatorio", 1) != 0;
            repeat.Checked = Ini.ReadInt(f, "repetir_tema", 0) != 0;
            showCard.Checked = Ini.ReadInt(f, "mostrar_tarjeta", 1) != 0;
            cardImage.Checked = Ini.ReadInt(f, "tarjeta_imagen", 1) != 0;
            cardPinned.Checked = Ini.ReadInt(f, "tarjeta_fija", 0) != 0;
            cardStyle.SelectedIndex = Ini.Read(f, "tarjeta_estilo", "vidrio").ToLowerInvariant() == "spotify" ? 1 : 0;
            cardPos.SelectedIndex = Math.Max(0, Math.Min(3, Ini.ReadInt(f, "tarjeta_posicion", 0)));
            cardSize.SelectedIndex = Math.Max(0, Math.Min(2, Ini.ReadInt(f, "tarjeta_tamano", 1)));
            cardSecs.Value = Math.Max(2, Math.Min(30, Ini.ReadInt(f, "tarjeta_segundos", 6)));
            for (int i = 0; i < 11; i++)
            {
                int k = Array.IndexOf(KeyCodes, Ini.ReadInt(f, BindIni[i], BindDefault[i]));
                keyCombos[i].SelectedIndex = k < 0 ? 0 : k;
            }
            Status("", true);
            if (!dirtyHooked)
            {
                dirtyHooked = true;
                EventHandler dirty = (s, e) => { if (!loading) Status(L.T("Sin guardar", "Unsaved"), false); };
                wheelName.TextChanged += dirty; wheelOn.CheckedChanged += dirty; volume.ValueChanged += dirty;
                foreach (var cb in new[] { shuffle, repeat, showCard, cardImage, cardPinned }) cb.CheckedChanged += dirty;
                foreach (var co in new[] { cardStyle, cardPos, cardSize }) co.SelectedIndexChanged += dirty;
                foreach (var co in keyCombos) co.SelectedIndexChanged += dirty;
                cardSecs.ValueChanged += dirty;
            }
            loading = false;
        }
        bool dirtyHooked, loading;

        string WheelLogoPath()
        {
            string v = Ini.Read(inst.IniPath, "portada_rueda", "ownwave_portada.jpg");
            if (v.Length == 0) return null;
            v = Environment.ExpandEnvironmentVariables(v);
            return Path.IsPathRooted(v) ? v : Path.Combine(inst.Plugins, v);
        }

        void SaveAll(bool show)
        {
            if (inst == null || !File.Exists(inst.IniPath)) { Msg.Show(this, L.T("Primero instalá OwnWave.", "Install OwnWave first."), "OwnWave"); return; }
            string f = inst.IniPath;
            try
            {
                Ini.Write(f, "idioma", L.En ? "en" : "es");
                Ini.Write(f, "nombre_rueda", wheelName.Text.Trim());
                Ini.Write(f, "emisora_en_rueda", wheelOn.Checked ? "1" : "0");
                if (wheelNewLogo != null)
                {
                    string ext = Path.GetExtension(wheelNewLogo).ToLowerInvariant();
                    if (ext == ".jpeg") ext = ".jpg";
                    string dest = Path.Combine(inst.Plugins, "ownwave_portada" + (ext == ".bmp" ? ".png" : ext));
                    foreach (var old in Directory.GetFiles(inst.Plugins, "ownwave_portada.*"))
                        if (!string.Equals(old, wheelNewLogo, StringComparison.OrdinalIgnoreCase)) File.Delete(old);
                    if (ext == ".bmp") using (var im = Img.Load(wheelNewLogo)) im.Save(dest, System.Drawing.Imaging.ImageFormat.Png);
                    else File.Copy(wheelNewLogo, dest, true);
                    Ini.Write(f, "portada_rueda", Path.GetFileName(dest));
                    wheelNewLogo = null;
                }
                Ini.Write(f, "volumen_radio", volume.Value.ToString());
                Ini.Write(f, "aleatorio", shuffle.Checked ? "1" : "0");
                Ini.Write(f, "repetir_tema", repeat.Checked ? "1" : "0");
                Ini.Write(f, "mostrar_tarjeta", showCard.Checked ? "1" : "0");
                Ini.Write(f, "tarjeta_imagen", cardImage.Checked ? "1" : "0");
                Ini.Write(f, "tarjeta_fija", cardPinned.Checked ? "1" : "0");
                Ini.Write(f, "tarjeta_estilo", cardStyle.SelectedIndex == 1 ? "spotify" : "vidrio");
                Ini.Write(f, "tarjeta_posicion", cardPos.SelectedIndex.ToString());
                Ini.Write(f, "tarjeta_tamano", cardSize.SelectedIndex.ToString());
                Ini.Write(f, "tarjeta_segundos", cardSecs.Value.ToString());
                for (int i = 0; i < 11; i++)
                    Ini.Write(f, BindIni[i], "0x" + KeyCodes[Math.Max(0, keyCombos[i].SelectedIndex)].ToString("X2"));
                if (show) Status(L.T("Guardado. Se ve la proxima vez que abras el juego.", "Saved. You'll see it the next time you open the game."), true);
            }
            catch (Exception ex) { Status(L.T("No se pudo guardar: ", "Couldn't save: ") + ex.Message, false); }
        }

        static void Wait(int ms)
        {
            var sw = Stopwatch.StartNew();
            while (sw.ElapsedMilliseconds < ms) { Application.DoEvents(); System.Threading.Thread.Sleep(5); }
        }
#if OWTEST  // solo en la version de pruebas (build.ps1 -Test): capturas de pantalla
        void SaveShot(string dir, string name)
        {
            using (var bmp = new Bitmap(Width, Height))
            {
                DrawToBitmap(bmp, new Rectangle(0, 0, Width, Height));
                bmp.Save(Path.Combine(dir, name + ".png"), System.Drawing.Imaging.ImageFormat.Png);
            }
        }

        public void Shoot(string outDir)
        {
            Show();
            gameDir.Text = @"C:\Games\vodka";  // en las capturas no van las carpetas de esta PC
            radiosDir.Text = @"C:\OwnWave Radios";
            for (int i = 0; i < pages.Count; i++)
            {
                ShowPage(i);
                Wait(120);
                if (i == 1) SaveShot(outDir, "transicion");
                Wait(500);
                SaveShot(outDir, "pagina" + i);
            }
            if (outDir.Length > 0) status.Text = "";
            ToggleSide();
            Wait(600);
            SaveShot(outDir, "panel_cerrado");
            ShowPage(0); Wait(700);
            foreach (var n in new[] { "vise_core.dll", "xinput1_4.dll" }) File.Delete(Path.Combine(inst.Dir, n));
            SetGameDir(inst.Dir);
            OfferUpdate(new Updater.Release { Version = "1.1.0", Notes = "", Page = "" });
            Wait(500);
            installLog.Text = L.T("OwnWave instalado.\nSe sacó la versión vieja de OwnWave.\nCarpeta de radios: ", "OwnWave installed.\nThe old OwnWave version was removed.\nRadios folder: ") + @"C:\Users\Nombre\Music\OwnWave Radios" + L.T("\nSe pasaron tus ajustes de la versión vieja.\nListo. Ahora armá tus radios en \"Mis radios\".", "\nYour settings from the old version were moved over.\nDone. Now set up your radios in \"My radios\".");
            installLog.ForeColor = Theme.Good;
            Wait(100);
            SaveShot(outDir, "sin_vise");
            ToggleSide();
            Wait(600);
            Status(L.T("Sin guardar", "Unsaved"), false);
            SaveShot(outDir, "aviso_abierto");
            int shot = 0;
            foreach (var m in new[] {
                new Msg(L.T("Primero instalá OwnWave (en la sección Instalar).", "Install OwnWave first (in the Install section)."), "OwnWave", MessageBoxButtons.OK, MessageBoxIcon.Information),
                new Msg(L.T("¿Desinstalar OwnWave?\n\nTus radios y ajustes quedan guardados. Los temas que bajó de YouTube se borran (se vuelven a bajar si lo reinstalás).", "Uninstall OwnWave?\n\nYour radios and settings are kept. Songs downloaded from YouTube are deleted (they download again if you reinstall)."), "OwnWave", MessageBoxButtons.YesNo, MessageBoxIcon.Question),
                new Msg(L.T("El juego está abierto (vodka.exe). Cerralo y volvé a probar.", "The game is running (vodka.exe). Close it and try again."), "OwnWave", MessageBoxButtons.OK, MessageBoxIcon.Warning) })
                using (m)
                {
                    m.Show(this); Wait(150);
                    using (var bmp = new Bitmap(m.Width, m.Height)) { m.DrawToBitmap(bmp, new Rectangle(0, 0, m.Width, m.Height)); bmp.Save(Path.Combine(outDir, "cartel" + shot++ + ".png"), System.Drawing.Imaging.ImageFormat.Png); }
                    m.Close();
                }
            if (radioList.Items.Count > 0)
            {
                using (var dlg = new RadioDialog((RadioInfo)radioList.Items[0].Tag, false))
                {
                    dlg.Show(this);
                    Application.DoEvents();
                    using (var bmp = new Bitmap(dlg.ClientSize.Width, dlg.ClientSize.Height))
                    {
                        dlg.DrawToBitmap(bmp, new Rectangle(0, 0, bmp.Width, bmp.Height));
                        bmp.Save(Path.Combine(outDir, "dialogo.png"), System.Drawing.Imaging.ImageFormat.Png);
                    }
                    dlg.Close();
                }
            }
            status.Text = "";
            Close();
        }

#endif

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            if (status.Text == L.T("Sin guardar", "Unsaved") &&
                Msg.Show(this, L.T("Hay cambios sin guardar. ¿Guardarlos?", "There are unsaved changes. Save them?"), "OwnWave", MessageBoxButtons.YesNo) == DialogResult.Yes)
                SaveAll(false);
            base.OnFormClosing(e);
        }
    }

    static class Program
    {
        public const string Version = "1.0.0";  // subirla en cada version que se pase (y AssemblyVersion arriba)
        public static string TestGame;
        public static bool JustUpdated;  // se abrio recien actualizado: instala solo el mod nuevo
        [DllImport("user32.dll")] static extern bool SetProcessDPIAware();

        [STAThread]
        static void Main()
        {
            try { SetProcessDPIAware(); } catch { }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            var a = Environment.GetCommandLineArgs();
#if OWTEST
            // Prueba interna: OwnWave Setup.exe --test <carpeta falsa con vodka.exe> <carpeta para resultados>
            if (a.Length >= 3 && a[1] == "--loadertest") { LoaderTest(a[2]); return; }
#endif
            // Actualizacion: ya no se sobrescribe a si mismo (evita falsos positivos de antivirus).
#if OWTEST
            if (a.Length >= 4 && a[1] == "--diag") { File.WriteAllText(a[3], new Install { Dir = a[2] }.DiagnosticText(), Encoding.UTF8); return; }  // prueba interna
            if (a.Length >= 4 && a[1] == "--test") { TestGame = a[2]; L.En = a.Length >= 5 && a[4] == "en"; Install.RadiosOverride = Path.Combine(a[3], "radios"); SelfTest(a[2], a[3]); return; }
#endif
            string idioma = "";
            try
            {
                string f = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "OwnWave", "setup.ini");
                if (File.Exists(f))
                    foreach (var line in File.ReadAllLines(f))
                        if (line.Trim().StartsWith("idioma=")) idioma = line.Trim().Substring(7).Trim();
            }
            catch { }
            L.En = idioma == "en" || (idioma.Length == 0 && System.Globalization.CultureInfo.CurrentUICulture.TwoLetterISOLanguageName != "es");
            Application.Run(new MainForm());
        }

#if OWTEST
        // Prueba de instalar y desinstalar: sin VISE, con VISE, y pasando desde la version vieja con otro mod al lado.
        static void LoaderTest(string outDir)
        {
            var log = new StringBuilder();
            Install.RadiosOverride = Path.Combine(outDir, "radios");
            foreach (var c in new[] { "sin_vise", "con_vise", "desde_vieja" })
            {
                string d = Path.Combine(outDir, c), old = Path.Combine(d, "shvi", "plugins");
                if (Directory.Exists(d)) Directory.Delete(d, true);
                Directory.CreateDirectory(d);
                File.WriteAllText(Path.Combine(d, "vodka.exe"), "x");
                if (c != "sin_vise") foreach (var n in new[] { "vise_core.dll", "xinput1_4.dll" }) File.WriteAllText(Path.Combine(d, n), "vise");
                if (c == "desde_vieja")
                {
                    Directory.CreateDirectory(Path.Combine(old, "ownwave_youtube", "cache"));
                    foreach (var n in new[] { "ownwave.asi", "ownwave_salida.exe", "otro_mod.asi", "ownwave_portada.png", @"ownwave_youtube\cache\a.m4a" }) File.WriteAllText(Path.Combine(old, n), n);
                    Ini.Write(Path.Combine(old, "ownwave.ini"), "nombre_rueda", "La mia");
                    Ini.Write(Path.Combine(old, "ownwave.ini"), "portada_rueda", "ownwave_portada.png");
                }
                var inst = new Install { Dir = d };
                Action<string> show = t => log.AppendLine("   " + t + ": " + string.Join("  ", Directory.GetFiles(d, "*", SearchOption.AllDirectories).Select(f => f.Substring(d.Length + 1)).OrderBy(f => f)));
                log.AppendLine("== " + c);
                try
                {
                    log.Append(inst.DoInstall(null));
                    string diag; int lvl = inst.Diagnose(out diag);
                    log.AppendLine("   vise=" + inst.ViseOk + " aldia=" + inst.UpToDate + " nombre=" + Ini.Read(inst.IniPath, "nombre_rueda", "?") + " diag=" + lvl + " " + diag);
                    show("instalado");
                    log.Append(inst.DoUninstall());
                    show("desinstalado");
                }
                catch (Exception ex) { log.AppendLine("   ERROR " + ex.Message); }
            }
            File.WriteAllText(Path.Combine(outDir, "loadertest.txt"), log.ToString(), Encoding.UTF8);
        }

        static void SelfTest(string game, string outDir)
        {
            var log = new StringBuilder();
            try
            {
                var inst = new Install { Dir = game };
                foreach (var n in new[] { "vise_core.dll", "xinput1_4.dll" }) File.WriteAllText(Path.Combine(game, n), "vise");
                log.AppendLine("launcher=" + Install.LauncherDir() + " detectar=" + string.Join(" | ", Install.Detect()));
                log.AppendLine("detect=" + Install.LooksLikeGame(game));
                log.Append(inst.DoInstall(null));
                log.AppendLine("installed=" + inst.Installed + " uptodate=" + inst.UpToDate);
                string radios = Ini.Read(inst.IniPath, "carpeta_radios", "");
                log.AppendLine("radios=" + radios);
                File.WriteAllText(Path.Combine(game, "vise.log"), "[INFO] ownwave: iniciado");
                string music = Path.Combine(outDir, "musica de prueba");
                Directory.CreateDirectory(music);
                for (int i = 0; i < 24; i++) File.WriteAllBytes(Path.Combine(music, "tema" + i + ".mp3"), new byte[16]);
                Action<string, string, string, string, Color, Color> add = (name, type, link, dir, c1, c2) =>
                {
                    string pic = Path.Combine(outDir, "tapa.png");
                    using (var bmp = new Bitmap(256, 256))
                    using (var g = Graphics.FromImage(bmp))
                    using (var bg = new LinearGradientBrush(new Rectangle(0, 0, 256, 256), c1, c2, 50f))
                    using (var ring = new Pen(Color.FromArgb(200, 255, 255, 255), 9))
                    {
                        g.SmoothingMode = SmoothingMode.AntiAlias;
                        g.FillRectangle(bg, 0, 0, 256, 256);
                        g.DrawEllipse(ring, 58, 58, 140, 140); g.DrawEllipse(ring, 108, 108, 40, 40);
                        bmp.Save(pic, System.Drawing.Imaging.ImageFormat.Png);
                    }
                    new RadioInfo { Folder = Path.Combine(radios, name), Name = name, Type = type, Link = link, MusicDir = dir, NewLogo = pic }.Save();
                };
                add(L.T("Clásicos de siempre", "All-time classics"), "youtube", "https://music.youtube.com/playlist?list=PL1234567890", "", Color.FromArgb(236, 64, 140), Color.FromArgb(90, 80, 230));
                add(L.T("Para manejar de noche", "Night drive"), "spotify", "https://open.spotify.com/playlist/1234567890", "", Color.FromArgb(20, 120, 110), Color.FromArgb(20, 30, 90));
                add(L.T("Rock nacional", "Rock mix"), "local", "", music, Color.FromArgb(240, 150, 50), Color.FromArgb(170, 40, 60));
                foreach (var d in Directory.GetDirectories(radios))
                {
                    var l = RadioInfo.Load(d);
                    log.AppendLine("radio: " + l.Name + " | " + l.Type + " | " + l.App + " | " + l.Describe() + " | logo=" + (l.Logo != null ? Path.GetFileName(l.Logo) : "-"));
                }
                // Pantallas.
                var f = new MainForm();
                f.CreateControl();
                f.Shoot(outDir);
                log.AppendLine("uninstall: " + inst.DoUninstall().Replace("\r\n", " "));
            }
            catch (Exception ex) { log.AppendLine("ERROR " + ex); }
            File.WriteAllText(Path.Combine(outDir, "test.txt"), log.ToString(), Encoding.UTF8);
        }
#endif
    }
}
