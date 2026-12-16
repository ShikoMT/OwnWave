// OwnWave Setup: instala OwnWave (mod de radio para GTA VI con ScriptHook VI) y lo configura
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
using System.Windows.Forms;

[assembly: AssemblyTitle("OwnWave Setup")]
[assembly: AssemblyDescription("Installer and configurator for OwnWave Custom Radio")]
[assembly: AssemblyCompany("OwnWave")]
[assembly: AssemblyProduct("OwnWave - Custom Radio for GTA VI")]
[assembly: AssemblyCopyright("Copyright (c) 2026 ShikoMT (GPL-3.0)")]
[assembly: AssemblyVersion("2.0.0.0")]
[assembly: AssemblyFileVersion("2.0.0.0")]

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

    // Los binarios del mod y ScriptHook VI viven en la carpeta "archivos\" junto a OwnWave Setup.exe.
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
        public string Shvi { get { return Path.Combine(Dir, "shvi"); } }
        public string Plugins { get { return Path.Combine(Shvi, "plugins"); } }
        public string IniPath { get { return Path.Combine(Plugins, "ownwave.ini"); } }
        public string Asi { get { return Path.Combine(Plugins, "ownwave.asi"); } }

        public static readonly string[] Exes = { "vodka.exe", "larp.exe" };

        public static bool LooksLikeGame(string dir)
        {
            if (string.IsNullOrEmpty(dir) || !Directory.Exists(dir)) return false;
            if (Exes.Any(e => File.Exists(Path.Combine(dir, e)))) return true;
            try { return Directory.GetFiles(dir, "*.exe").Length > 0; } catch { return false; }  // otro port: cualquier carpeta con el .exe del juego
        }

        // Un cargador de ScriptHook VI (con cualquier nombre) lleva adentro el nombre de su nucleo.
        public static bool IsShviLoader(string path)
        {
            try
            {
                if (!File.Exists(path)) return false;
                var b = File.ReadAllBytes(path);
                return Contains(b, Encoding.ASCII.GetBytes("shvi_core.dll")) || Contains(b, Encoding.Unicode.GetBytes("shvi_core.dll"));
            }
            catch { return false; }
        }
        static bool Contains(byte[] hay, byte[] needle)
        {
            for (int i = 0; i + needle.Length <= hay.Length; i++)
            {
                int k = 0;
                while (k < needle.Length && hay[i + k] == needle[k]) k++;
                if (k == needle.Length) return true;
            }
            return false;
        }

        public bool LoaderOk { get { return IsShviLoader(Path.Combine(Dir, "hid.dll")) || IsShviLoader(Path.Combine(Dir, "xinput1_4.dll")); } }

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

        // Que paso la ultima vez que se abrio el juego, segun el log de ScriptHook VI: 1 bien, 0 sin datos, -1 problema.
        public int Diagnose(out string text)
        {
            string log = Path.Combine(Shvi, "shvi.log");
            if (!LoaderOk) { text = L.T("ScriptHook VI no está activo: otro mod reemplazó su archivo de carga. Tocá Reinstalar para arreglarlo.", "ScriptHook VI isn't active: another mod replaced its loader file. Click Reinstall to fix it."); return -1; }
            if (!File.Exists(log)) { text = L.T("Todavía no se abrió el juego con ScriptHook VI. Abrilo una vez y volvé a mirar acá.", "The game hasn't been launched with ScriptHook VI yet. Launch it once and check back here."); return 0; }
            DateTime lt = File.GetLastWriteTime(log);
            if (lt < File.GetLastWriteTime(Asi)) { text = L.T("Desde que instalaste no se abrió el juego, o ScriptHook VI no arrancó. Abrilo una vez y volvé a mirar acá.", "The game hasn't been launched since you installed, or ScriptHook VI didn't start. Launch it once and check back here."); return 0; }
            string all = ReadShared(log);
            string when = " (" + lt.ToString("dd/MM HH:mm") + ")";
            if (all.Contains("[plugin] ownwave: iniciado")) { text = L.T("La última vez que abriste el juego OwnWave arrancó bien", "Last time you launched the game OwnWave started fine") + when + "."; return 1; }
            if (all.Contains("plugin ownwave.asi")) { text = L.T("OwnWave se cargó pero no llegó a iniciar", "OwnWave loaded but didn't start") + when + L.T(": entrá a la partida y esperá unos segundos.", ": get into the game and wait a few seconds."); return 0; }
            text = L.T("ScriptHook VI arrancó pero no cargó OwnWave", "ScriptHook VI started but didn't load OwnWave") + when + L.T(". Tocá Reinstalar; si sigue igual, usá \"Copiar diagnóstico\".", ". Click Reinstall; if it keeps failing, use \"Copy diagnostics\"."); return -1;
        }

        // Todo lo necesario para ver que pasa en otra PC: los .dll de la carpeta, y el final de los logs.
        public string DiagnosticText()
        {
            var sb = new StringBuilder();
            sb.AppendLine("OwnWave " + Program.Version + " - diagnóstico " + DateTime.Now.ToString("yyyy-MM-dd HH:mm"));
            sb.AppendLine("Carpeta: " + Dir);
            string d; int lvl = Diagnose(out d);
            sb.AppendLine("Estado: " + lvl + " " + d);
            sb.AppendLine("Instalado: " + Installed + "  Al día: " + UpToDate + "  Cargador ScriptHook: " + LoaderOk);
            sb.AppendLine("--- .dll y .asi");
            foreach (var dir in new[] { Dir, Path.Combine(Dir, "plugins"), Shvi, Plugins })
                if (Directory.Exists(dir))
                    foreach (var f in Directory.GetFiles(dir).Where(x => x.EndsWith(".dll", StringComparison.OrdinalIgnoreCase) || x.EndsWith(".asi", StringComparison.OrdinalIgnoreCase)))
                        sb.AppendLine("  " + f.Substring(Dir.Length).TrimStart('\\') + "  " + new FileInfo(f).Length + "  " + File.GetLastWriteTime(f).ToString("yyyy-MM-dd HH:mm") + (IsShviLoader(f) ? "  [ScriptHook VI]" : "") + "  " + DescribeDll(f));
            foreach (var lg in new[] { Path.Combine(Shvi, "shvi.log"), Path.Combine(Dir, "vise.log") })
            {
                sb.AppendLine("--- " + Path.GetFileName(lg) + (File.Exists(lg) ? " " + File.GetLastWriteTime(lg).ToString("yyyy-MM-dd HH:mm") : " (no existe)"));
                var lines = ReadShared(lg).Split('\n').Where(l => !l.Contains("rueda: cambio") && !l.Contains("script linked")).ToArray();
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

        // Busca vodka.exe / larp.exe en los lugares de siempre (hasta 3 carpetas de profundidad).
        public static List<string> Detect()
        {
            var found = new List<string>();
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
            return found.Distinct(StringComparer.OrdinalIgnoreCase).ToList();
        }
        static void Walk(string dir, int depth, List<string> found)
        {
            if (found.Count > 10 || !Directory.Exists(dir)) return;
            if (LooksLikeGame(dir)) { found.Add(dir); return; }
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
            Directory.CreateDirectory(Path.Combine(Shvi, "natives"));
            Directory.CreateDirectory(Plugins);

            // ScriptHook VI: el cargador principal es hid.dll (no choca con VISE en xinput1_4.dll, OptiScaler en dxgi.dll ni MFG en winmm.dll).
            // Si otro mod ya usa hid.dll, cae a xinput1_4.dll.
            string loaderH = Path.Combine(Dir, "hid.dll");
            string loaderX = Path.Combine(Dir, "xinput1_4.dll");
            string loaderV = Path.Combine(Dir, "version.dll");
            // Limpiar version.dll viejo de ScriptHook VI (vodka no lo importa directo y vodka-launcher lo cargaba al pedo).
            if (IsShviLoader(loaderV))
            {
                try { File.Delete(loaderV); }
                catch { log.AppendLine(L.T("Aviso: no se pudo borrar el version.dll viejo (cerrá el launcher de vodka si sigue abierto).", "Note: couldn't remove the old version.dll (close the vodka launcher if it's still open).")); }
            }
            bool hidFree = !File.Exists(loaderH) || IsShviLoader(loaderH);
            bool xinputFree = !File.Exists(loaderX) || IsShviLoader(loaderX);
            if (!hidFree && !xinputFree)
                throw new Exception(L.T("No se puede activar ScriptHook VI: los dos archivos que usa ya son de otros mods: ", "ScriptHook VI can't be enabled: both files it uses already belong to other mods: ") +
                    DescribeDll(loaderH) + L.T(" y ", " and ") + DescribeDll(loaderX) + L.T(".\nSacá o renombrá uno de los dos (o pasale a quien te ayuda el \"Copiar diagnóstico\").", ".\nRemove or rename one of them (or send \"Copy diagnostics\" to whoever helps you)."));
            if (hidFree)
            {
                CopyIfDifferent(loaderH, "hid.dll");
                // si quedo un xinput1_4.dll viejo de ScriptHook VI, sacarlo para que no se cargue dos veces
                if (IsShviLoader(loaderX))
                {
                    File.Delete(loaderX);
                    string old = loaderX + ".antes-de-ownwave";
                    if (File.Exists(old)) File.Move(old, loaderX);
                }
                log.AppendLine(L.T("Cargador de ScriptHook VI: hid.dll.", "ScriptHook VI loader: hid.dll."));
            }
            else
            {
                log.AppendLine(L.T("Ya hay otro mod en hid.dll: ScriptHook VI se instala como xinput1_4.dll.", "Another mod already uses hid.dll: ScriptHook VI is installed as xinput1_4.dll."));
                CopyIfDifferent(loaderX, "xinput1_4.dll");
                log.AppendLine(L.T("Cargador de ScriptHook VI: xinput1_4.dll.", "ScriptHook VI loader: xinput1_4.dll."));
            }
            string core = Path.Combine(Shvi, "shvi_core.dll");
            var ourCore = Payload.Read("shvi_core.dll");
            if (File.Exists(core) && !File.ReadAllBytes(core).SequenceEqual(ourCore))
            {
                var r = MessageBox.Show(owner, L.T("Ya tenes otra version de ScriptHook VI.\n\nQueres reemplazarla por la que viene con OwnWave? (Recomendado: si.)", "You already have another version of ScriptHook VI.\n\nReplace it with the one included with OwnWave? (Recommended: yes.)"),
                    "OwnWave", MessageBoxButtons.YesNo, MessageBoxIcon.Question);
                if (r == DialogResult.Yes) { File.Copy(core, core + ".antes-de-ownwave", true); CopyIfDifferent(core, "shvi_core.dll"); }
            }
            else CopyIfDifferent(core, "shvi_core.dll");
            string natives = Path.Combine(Shvi, "natives", "1794606036.json");
            if (!File.Exists(natives)) CopyIfDifferent(natives, "1794606036.json");
            log.AppendLine(L.T("ScriptHook VI listo.", "ScriptHook VI ready."));

            // El mod.
            bool wasInstalled = Installed;
            CopyIfDifferent(Asi, "ownwave.asi");
            string salida = Path.Combine(Plugins, "ownwave_salida.exe");
            CopyIfDifferent(salida, "ownwave_salida.exe");
            log.AppendLine(wasInstalled ? L.T("OwnWave actualizado.", "OwnWave updated.") : L.T("OwnWave instalado.", "OwnWave installed."));

            // Versiones viejas o de prueba: sacarlas para que no suenen dos a la vez.
            string oldAsi = Path.Combine(Plugins, "radio_custom.asi");
            string oldIni = Path.Combine(Plugins, "radio_custom.ini");
            if (File.Exists(oldAsi))
            {
                File.Delete(oldAsi);
                log.AppendLine(L.T("Se saco la version vieja (radio_custom.asi).", "The old version (radio_custom.asi) was removed."));
            }
            string testAsi = Path.Combine(Plugins, "ownwave2.asi");
            if (File.Exists(testAsi)) File.Delete(testAsi);

            // Ajustes: se conservan si ya estaban.
            if (!File.Exists(IniPath))
            {
                if (File.Exists(oldIni))
                {
                    File.Copy(oldIni, IniPath);
                    log.AppendLine(L.T("Se usaron tus ajustes de la version vieja.", "Your settings from the old version were kept."));
                }
                else
                {
                    File.WriteAllBytes(IniPath, Res.Get("ow.ini"));
                    string radios = DefaultRadiosDir();
                    Directory.CreateDirectory(radios);
                    Ini.Write(IniPath, "carpeta_radios", radios);
                    log.AppendLine(L.T("Carpeta de radios: ", "Radios folder: ") + radios);
                }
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

        public string DoUninstall(bool alsoShvi)
        {
            var log = new StringBuilder();
            if (File.Exists(Asi)) { File.Delete(Asi); log.AppendLine(L.T("OwnWave desinstalado (tus ajustes y radios quedan guardados).", "OwnWave uninstalled (your settings and radios are kept).")); }
            string salida = Path.Combine(Plugins, "ownwave_salida.exe");
            if (File.Exists(salida)) { try { File.Delete(salida); } catch { } }
            // yt-dlp, deno y los temas de YouTube que bajo el mod (se vuelven a bajar si se reinstala).
            string yt = Path.Combine(Plugins, "ownwave_youtube");
            try { if (Directory.Exists(yt)) { Directory.Delete(yt, true); log.AppendLine(L.T("Se borraron las herramientas y temas de YouTube que habia bajado.", "Removed the YouTube tools and songs it had downloaded.")); } }
            catch { log.AppendLine(L.T("No se pudo borrar ownwave_youtube (el juego esta abierto?).", "Couldn't delete ownwave_youtube (is the game open?).")); }
            if (alsoShvi)
            {
                string loaderH = Path.Combine(Dir, "hid.dll");
                if (IsShviLoader(loaderH)) { File.Delete(loaderH); log.AppendLine(L.T("ScriptHook VI desactivado (hid.dll).", "ScriptHook VI disabled (hid.dll).")); }
                string loaderV = Path.Combine(Dir, "version.dll");
                if (IsShviLoader(loaderV)) { try { File.Delete(loaderV); log.AppendLine(L.T("ScriptHook VI desactivado (version.dll).", "ScriptHook VI disabled (version.dll).")); } catch { } }
                string loader = Path.Combine(Dir, "xinput1_4.dll");
                if (IsShviLoader(loader))
                {
                    File.Delete(loader);
                    string bak = loader + ".antes-de-ownwave";
                    if (File.Exists(bak)) { File.Move(bak, loader); log.AppendLine(L.T("Se volvio a poner el xinput1_4.dll que tenias antes.", "Your previous xinput1_4.dll was restored.")); }
                    log.AppendLine(L.T("ScriptHook VI desactivado.", "ScriptHook VI disabled."));
                }
            }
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
            return L.T("Musica de la PC - ", "PC music - ") + n + (n == 1 ? L.T(" tema", " song") : L.T(" temas", " songs"));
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

            UI.Label(this, L.T("De donde sale la musica", "Where the music comes from"), 24, 96, UI.H2, Theme.Text);
            tLocal = UI.Radio(this, L.T("Musica de mi PC (mp3, m4a, flac...)", "Music on my PC (mp3, m4a, flac...)"), 24, 128);
            tSpot = UI.Radio(this, L.T("Playlist de Spotify", "Spotify playlist"), 24, 156);
            tYt = UI.Radio(this, L.T("Playlist de YouTube / YouTube Music", "YouTube / YouTube Music playlist"), 24, 184);

            localPanel = new Clear { Left = 24, Top = 222, Width = 460, Height = 150 };
            Controls.Add(localPanel);
            UI.Label(localPanel, L.T("Carpeta con la musica", "Music folder"), 0, 0, UI.Body, Theme.Dim);
            music = UI.Text(localPanel, 0, 26, 340);
            music.Text = r.MusicDir;
            UI.Button(localPanel, L.T("Buscar...", "Browse..."), 350, 22, 100, false, (s, e) => PickMusic());
            UI.Label(localPanel, L.T("La musica queda donde esta: no se copia ni se mueve.\nTambien entran los temas de las subcarpetas.", "Your music stays where it is: nothing is copied or moved.\nSongs in subfolders are included too."), 0, 64, UI.Small, Theme.Dim);

            linkPanel = new Clear { Left = 24, Top = 222, Width = 460, Height = 150 };
            Controls.Add(linkPanel);
            UI.Label(linkPanel, L.T("Enlace de la playlist", "Playlist link"), 0, 0, UI.Body, Theme.Dim);
            link = UI.Text(linkPanel, 0, 26, 450); link.Text = r.Link;
            linkHelp = UI.Label(linkPanel, "", 0, 60, UI.Small, Theme.Dim, 450);
            ytWhereLbl = UI.Label(linkPanel, L.T("Se abre en", "Opens in"), 0, 104, UI.Body, Theme.Dim);
            ytWhere = UI.Combo(linkPanel, 90, 100, 300, new string[0]);
            FillWhere(r.Browser);
            ytWhere.SelectedIndexChanged += (s, e) => WhereChanged();

            UI.Label(this, L.T("Caratula", "Cover"), 520, 20, UI.H2, Theme.Text);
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
            using (var d = new OpenFileDialog { Title = L.T("Elegi el .exe de tu app de YouTube Music", "Choose your YouTube Music app's .exe"), Filter = L.T("Programas (*.exe)|*.exe", "Programs (*.exe)|*.exe") })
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
                ? L.T("En YouTube o YouTube Music: abri la playlist > Compartir > Copiar enlace. Tiene que ser publica o no listada. Suena sin abrir el navegador: el mod baja los temas solo (la primera vez baja yt-dlp, unos 70 MB).", "In YouTube or YouTube Music: open the playlist > Share > Copy link. It must be public or unlisted. It plays without opening a browser: the mod downloads the songs itself (the first time it downloads yt-dlp, about 70 MB).")
                : L.T("En Spotify: clic derecho en la playlist > Compartir > Copiar enlace. Al subir al auto con esta radio, la playlist se abre sola.", "In Spotify: right-click the playlist > Share > Copy link. When you get in a car with this radio, the playlist opens by itself.");
            picHelp.Text = tLocal.Checked
                ? L.T("Aparece en pantalla al elegir la radio. Mejor cuadrada.", "Shown on screen when you pick the radio. Square works best.")
                : L.T("Aparece al elegir la radio. Si no pones ninguna, el mod baja sola la de la playlist.", "Shown when you pick the radio. If you don't set one, the mod downloads the playlist's cover.");
        }

        void ShowPic(string path)
        {
            var old = pic.Image;
            using (var src = Img.Load(path))
                pic.Image = src != null ? Img.Square(src, 210) : Img.Placeholder(210, L.T("Sin caratula\n(clic para elegir)", "No cover\n(click to choose)"));
            if (old != null) old.Dispose();
        }

        void PickMusic()
        {
            using (var d = new FolderBrowserDialog { Description = L.T("Elegi la carpeta con la musica de esta radio", "Choose the folder with this radio's music"), ShowNewFolderButton = false })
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
            using (var d = new OpenFileDialog { Title = L.T("Caratula de la radio", "Radio cover"), Filter = Img.Filter })
                if (d.ShowDialog(this) == DialogResult.OK)
                {
                    using (var test = Img.Load(d.FileName))
                        if (test == null) { MessageBox.Show(this, L.T("No se pudo abrir esa imagen.", "That image could not be opened."), "OwnWave"); return; }
                    r.NewLogo = d.FileName; r.RemoveLogo = false;
                    ShowPic(d.FileName);
                }
        }

        void Accept()
        {
            string n = name.Text.Trim();
            if (n.Length == 0) { MessageBox.Show(this, L.T("Ponele un nombre a la radio.", "Give the radio a name."), "OwnWave"); return; }
            if (tLocal.Checked)
            {
                string m = music.Text.Trim();
                string where = m.Length > 0 ? Environment.ExpandEnvironmentVariables(m) : r.Folder;
                if (m.Length > 0 && !Directory.Exists(where)) { MessageBox.Show(this, L.T("Esa carpeta de musica no existe.", "That music folder does not exist."), "OwnWave"); return; }
                if (m.Length == 0 && (r.Folder == null || !Directory.Exists(r.Folder) || RadioInfo.CountAudio(r.Folder, true) == 0))
                { MessageBox.Show(this, L.T("Elegi la carpeta donde esta la musica.", "Choose the folder where the music is."), "OwnWave"); return; }
                if (RadioInfo.CountAudio(where, true) == 0)
                { MessageBox.Show(this, L.T("En esa carpeta no hay musica (mp3, m4a, aac, wav, flac o wma).\nSin musica, la radio no aparece en el juego.", "There is no music in that folder (mp3, m4a, aac, wav, flac or wma).\nWithout music, the radio won't show up in the game."), "OwnWave"); return; }
                r.Type = "local"; r.MusicDir = m;
            }
            else
            {
                string l = link.Text.Trim();
                bool yt = tYt.Checked;
                if (yt && l.Length == 0) { MessageBox.Show(this, L.T("Pega el enlace de la playlist de YouTube.", "Paste the YouTube playlist link."), "OwnWave"); return; }
                if (l.Length > 0 && !(yt ? (l.Contains("youtube.com") || l.Contains("youtu.be")) : l.Contains("spotify")))
                {
                    if (MessageBox.Show(this, yt ? L.T("Ese enlace no parece de YouTube. Guardarlo igual?", "That link doesn't look like YouTube. Save it anyway?") : L.T("Ese enlace no parece de Spotify. Guardarlo igual?", "That link doesn't look like Spotify. Save it anyway?"),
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
        Label volumeLbl, sinkStatus;
        CheckBox onStart, shuffle, repeat, showCard, cardImage, cardPinned, evenVol, captureApps;
        ComboBox appCombo, cardStyle, cardPos, cardSize;
        Stepper cardSecs, spatialRange;
        TextBox sinkName;
        Control spCard;
        Button vbBtn;

        [DllImport("winmm.dll")] static extern uint waveOutGetNumDevs();
        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        struct WAVEOUTCAPSW
        {
            public ushort wMid, wPid;
            public uint vDriverVersion;
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string szPname;
            public uint dwFormats;
            public ushort wChannels, wReserved1;
            public uint dwSupport;
        }
        [DllImport("winmm.dll", CharSet = CharSet.Unicode)]
        static extern uint waveOutGetDevCapsW(UIntPtr uDeviceID, out WAVEOUTCAPSW pwoc, uint cbwoc);
        static bool HasAudioOutput(string needle)
        {
            if (string.IsNullOrWhiteSpace(needle)) return false;
            try
            {
                uint n = waveOutGetNumDevs();
                uint sz = (uint)Marshal.SizeOf(typeof(WAVEOUTCAPSW));
                for (uint i = 0; i < n; i++)
                {
                    WAVEOUTCAPSW c;
                    if (waveOutGetDevCapsW((UIntPtr)i, out c, sz) == 0 && c.szPname != null &&
                        c.szPname.IndexOf(needle.Trim(), StringComparison.OrdinalIgnoreCase) >= 0)
                        return true;
                }
            }
            catch { }
            return false;
        }
        void UpdateSinkStatus()
        {
            if (sinkStatus == null || sinkName == null) return;
            string s = sinkName.Text.Trim();
            bool needVb = false;
            if (!captureApps.Checked)
            {
                sinkStatus.Text = L.T("Spotify suena directo (sin efecto de distancia).", "Spotify plays directly (no distance effect).");
                sinkStatus.ForeColor = Theme.Dim;
            }
            else if (HasAudioOutput(s))
            {
                sinkStatus.Text = L.T("Salida encontrada: listo para sonido en el juego.", "Output found: ready for in-game sound.");
                sinkStatus.ForeColor = Theme.Good;
            }
            else
            {
                sinkStatus.Text = L.T("Para que Spotify suene a distancia, instalá VB-Cable (gratis):", "For Spotify distance audio, install VB-Cable (free):");
                sinkStatus.ForeColor = Theme.Dim;
                needVb = true;
            }
            if (vbBtn != null) vbBtn.Visible = needVb;
            if (spCard != null) spCard.Height = needVb ? 226 : 182;
        }
        // Teclas
        readonly ComboBox[] keyCombos = new ComboBox[12];

        static readonly string[] AppLabels = { "Spotify", "YouTube Music", L.T("Cualquiera que suene", "Whatever is playing") };
        static readonly string[] AppIds = { "spotify", "youtube", "" };

        static readonly string[] KeyNames = { L.T("Ninguna", "None"), "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
            "Num 0", "Num 1", "Num 2", "Num 3", "Num 4", "Num 5", "Num 6", "Num 7", "Num 8", "Num 9", "Num *", "Num +", "Num -", "Num /", "Num .",
            "Insert", L.T("Supr", "Delete"), L.T("Inicio", "Home"), L.T("Fin", "End"), L.T("RePag", "PgUp"), L.T("AvPag", "PgDn") };
        static readonly int[] KeyCodes = { 0, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x7B,
            0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x6D, 0x6F, 0x6E, 0x2D, 0x2E, 0x24, 0x23, 0x21, 0x22 };
        static readonly string[] BindIni = { "tecla_menu", "tecla_encender", "tecla_radio_siguiente", "tecla_radio_anterior", "tecla_siguiente",
            "tecla_anterior", "tecla_volumen_menos", "tecla_volumen_mas", "tecla_reproductor", "tecla_pausa", "tecla_repetir", "tecla_aleatorio" };
        static readonly string[] BindLabel = { L.T("Abrir el menu", "Open the menu"), L.T("Prender / apagar", "Turn on / off"), L.T("Radio siguiente", "Next radio"), L.T("Radio anterior", "Previous radio"), L.T("Tema siguiente", "Next song"),
            L.T("Tema anterior", "Previous song"), L.T("Bajar volumen", "Volume down"), L.T("Subir volumen", "Volume up"), L.T("Reproductor fijo", "Pinned player"), L.T("Play / pausa", "Play / pause"), L.T("Repetir", "Repeat"), L.T("Aleatorio", "Shuffle") };
        static readonly int[] BindDefault = { 0x6F, 0x60, 0x66, 0x64, 0x63, 0x61, 0x6D, 0x6B, 0x68, 0x65, 0x67, 0x69 };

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
            Activated += (s, e) => UpdateSinkStatus();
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
        Button saveBtn;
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
            status.SetBounds(18, side.Height - 118, w - 36, status.Height);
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
                MessageBox.Show(this, L.T("Primero instala OwnWave (en la seccion Instalar).", "Install OwnWave first (in the Install section)."), "OwnWave", MessageBoxButtons.OK, MessageBoxIcon.Information);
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
            new System.Threading.Thread(() =>
            {
                var rel = Updater.Latest();
                if (rel == null || Updater.Compare(rel.Version, Program.Version) <= 0) return;
                try { BeginInvoke(new Action(() => OfferUpdate(rel))); } catch { }
            }) { IsBackground = true }.Start();
        }

        void OfferUpdate(Updater.Release rel)
        {
            update = rel;
            if (updateBtn == null)
            {
                updateBtn = UI.Button(content, "", 0, 0, 230, true, (s, e) => RunUpdate());
                content.Resize += (s, e) => PlaceUpdateBtn();
            }
            updateBtn.Text = L.T("Descargar v", "Download v") + rel.Version;
            PlaceUpdateBtn();
            string notes = rel.Notes.Trim();
            if (notes.Length > 600) notes = notes.Substring(0, 600) + "...";
            var r = MessageBox.Show(this, L.T("Hay una versión nueva de OwnWave: v", "A new version of OwnWave is available: v") + rel.Version +
                L.T(" (tenés la v", " (you have v") + Program.Version + ").\n\n" + (notes.Length > 0 ? notes + "\n\n" : "") +
                L.T("¿Querés abrir la página de GitHub para descargarla?", "Open the GitHub release page to download it?"),
                "OwnWave", MessageBoxButtons.YesNo, MessageBoxIcon.Information);
            if (r == DialogResult.Yes) RunUpdate();
        }

        void PlaceUpdateBtn()
        {
            if (updateBtn == null) return;
            updateBtn.Left = content.ClientSize.Width - updateBtn.Width - 12;
            updateBtn.Top = content.ClientSize.Height - updateBtn.Height - 34;
            updateBtn.BringToFront();
        }

        void RunUpdate()
        {
            if (update != null) Updater.OpenPage(update);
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
            UI.Label(hero, L.T("Tu emisora en la rueda de radio: tu música local, Spotify o YouTube Music.", "Your station on the radio wheel: your local music, Spotify or YouTube Music."), 272, 90, UI.Body, Theme.Text, 470);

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

            installLog = UI.Label(p, "", 38, 412, UI.Body, Theme.Text, 740);

            var req = UI.Card(p, 36, 500, 750, 128);
            UI.Label(req, L.T("Que hace falta", "Requirements"), 22, 14, UI.H2, Theme.Text);
            UI.Label(req, L.T("- GTA VI en PC (modo historia).\n", "- GTA VI on PC (story mode).\n") +
                          L.T("- Un teclado con pad numerico (las teclas se pueden cambiar en Teclas).\n", "- A keyboard with a numpad (keys can be changed in Keys).\n") +
                          L.T("- ScriptHook VI viene incluido: no hay que bajar nada mas.", "- ScriptHook VI is included: nothing else to download."), 22, 42, UI.Body, Theme.Dim, 700);
        }

        void PickGameDir()
        {
            using (var d = new FolderBrowserDialog { Description = L.T("Elegi la carpeta desde donde abris el juego", "Choose the folder you launch the game from"), ShowNewFolderButton = false })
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
            if (found.Count == 0) { MessageBox.Show(this, L.T("No encontre el juego. Elegi la carpeta con Buscar...", "Couldn't find the game. Choose the folder with Browse..."), "OwnWave"); return; }
            gameDir.Text = found[0];
            SetGameDir(found[0]);
            if (found.Count > 1) MessageBox.Show(this, L.T("Encontre varias:\n\n", "Found several:\n\n") + string.Join("\n", found) + L.T("\n\nPuse la primera. Si es otra, elegila con Buscar...", "\n\nI picked the first one. If it's another, choose it with Browse..."), "OwnWave");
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
                installState.Text = dir.Length == 0 ? L.T("Elegi la carpeta del juego.", "Choose the game folder.") : L.T("En esa carpeta no hay ningun .exe para abrir el juego.", "That folder has no .exe to launch the game.");
                installState.ForeColor = Theme.Bad;
                installBtn.Enabled = false; uninstallBtn.Enabled = false;
                return;
            }
            installBtn.Enabled = true;
            uninstallBtn.Enabled = inst.Installed;
            if (!inst.Installed) { installState.Text = L.T("OwnWave no esta instalado ahi todavia.", "OwnWave isn't installed there yet."); installState.ForeColor = Theme.Dim; installBtn.Text = L.T("Instalar", "Install"); }
            else if (inst.UpToDate) { installState.Text = L.T("OwnWave esta instalado y al dia.", "OwnWave is installed and up to date."); installState.ForeColor = Theme.Good; installBtn.Text = L.T("Reinstalar", "Reinstall"); }
            else { installState.Text = L.T("OwnWave esta instalado, pero esta es una version mas nueva.", "OwnWave is installed, but this is a newer version."); installState.ForeColor = Theme.Accent; installBtn.Text = L.T("Actualizar", "Update"); }
            ShowDiagnosis();
            if (File.Exists(inst.IniPath)) LoadAll();
        }
        void ShowDiagnosis()
        {
            if (inst == null || !inst.Installed) { diagState.Text = ""; return; }
            string t;
            int lvl = inst.Diagnose(out t);
            diagState.Text = t;
            diagState.ForeColor = lvl > 0 ? Theme.Good : lvl < 0 ? Theme.Bad : Theme.Dim;
            if (lvl < 0 && !inst.LoaderOk) { installState.Text = L.T("OwnWave está instalado, pero ScriptHook VI no está activo.", "OwnWave is installed, but ScriptHook VI isn't active."); installState.ForeColor = Theme.Bad; installBtn.Text = L.T("Reparar", "Repair"); }
        }

        void CopyDiagnostics()
        {
            if (inst == null) { MessageBox.Show(this, L.T("Elegí primero la carpeta del juego.", "Choose the game folder first."), "OwnWave"); return; }
            try { Clipboard.SetText(inst.DiagnosticText()); } catch { }
            MessageBox.Show(this, L.T("Listo: el diagnóstico quedó copiado. Pegalo (Ctrl+V) en un mensaje para quien te ayuda.", "Done: the diagnostics were copied. Paste them (Ctrl+V) in a message to whoever helps you."), "OwnWave", MessageBoxButtons.OK, MessageBoxIcon.Information);
        }

        bool CheckGameClosed()
        {
            string running = Install.GameRunning();
            if (running == null) return true;
            MessageBox.Show(this, L.T("El juego esta abierto (", "The game is running (") + running + L.T("). Cerralo y volve a probar.", "). Close it and try again."), "OwnWave", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return false;
        }

        void DoInstall()
        {
            if (inst == null || !CheckGameClosed()) return;
            try
            {
                string log = inst.DoInstall(this);
                installLog.Text = log + L.T("\nListo. Ahora arma tus radios en \"Mis radios\".", "\nDone. Now set up your radios in \"My radios\".");
                installLog.ForeColor = Theme.Good;
                SetGameDir(inst.Dir);
                Status(L.T("Instalado", "Installed"), true);
            }
            catch (UnauthorizedAccessException)
            {
                installLog.Text = L.T("Windows no dejo escribir en esa carpeta. Abri OwnWave Setup como administrador (clic derecho > Ejecutar como administrador).", "Windows didn't allow writing to that folder. Run OwnWave Setup as administrator (right-click > Run as administrator).");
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
            var r = MessageBox.Show(this, L.T("Desinstalar OwnWave?\n\nTus radios y ajustes quedan guardados.\n\nQueres sacar tambien ScriptHook VI? (Si = sacar todo, No = solo OwnWave)", "Uninstall OwnWave?\n\nYour radios and settings are kept.\n\nRemove ScriptHook VI too? (Yes = remove everything, No = only OwnWave)"),
                "OwnWave", MessageBoxButtons.YesNoCancel, MessageBoxIcon.Question);
            if (r == DialogResult.Cancel) return;
            try
            {
                installLog.Text = inst.DoUninstall(r == DialogResult.Yes);
                installLog.ForeColor = Theme.Text;
                SetGameDir(inst.Dir);
            }
            catch (Exception ex) { installLog.Text = L.T("No se pudo desinstalar: ", "Couldn't uninstall: ") + ex.Message; installLog.ForeColor = Theme.Bad; }
        }

        // ---------------- Emisora en la rueda
        void BuildWheel(Panel p)
        {
            UI.Label(p, L.T("Emisora en la rueda", "Radio wheel station"), 36, 28, UI.H1, Theme.Text);
            UI.Label(p, L.T("Asi se ve tu emisora en la rueda de radio del juego.", "This is how your station looks on the game's radio wheel."), 38, 70, UI.Body, Theme.Dim);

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
            UI.Label(c, L.T("Si lo apagas, la musica suena en el lugar de \"radio apagada\".", "If you turn this off, the music plays in the \"radio off\" slot."), 336, 258, UI.Small, Theme.Dim, 380);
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
                        if (test == null) { MessageBox.Show(this, L.T("No se pudo abrir esa imagen.", "That image could not be opened."), "OwnWave"); return; }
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
            UI.Label(p, L.T("Cada radio es tu musica de la PC o una playlist de Spotify / YouTube Music. En el juego se cambia con Num 4 y Num 6.", "Each radio is music from your PC or a Spotify / YouTube Music playlist. In game, switch with Num 4 and Num 6."), 38, 70, UI.Body, Theme.Dim, 750);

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
            radioList.Columns.Add(L.T("Musica", "Music"), 390);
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
            UI.Label(p, L.T("Tambien hay siempre una radio \"App de musica\": maneja lo que este sonando en Spotify o YouTube Music.", "There's always a \"Music app\" radio too: it controls whatever is playing in Spotify or YouTube Music."), 38, 618, UI.Small, Theme.Dim, 750);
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
            if (root.Length == 0) { MessageBox.Show(this, L.T("Primero elegi la carpeta de radios.", "Choose the radios folder first."), "OwnWave"); return; }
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
                catch (Exception ex) { MessageBox.Show(this, L.T("No se pudo guardar la radio: ", "Couldn't save the radio: ") + ex.Message, "OwnWave"); }
                RefreshRadios();
            }
        }

        RadioInfo Selected()
        {
            if (radioList.SelectedItems.Count == 0) { MessageBox.Show(this, L.T("Elegi una radio de la lista.", "Choose a radio from the list."), "OwnWave"); return null; }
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
                catch (Exception ex) { MessageBox.Show(this, L.T("No se pudo guardar la radio: ", "Couldn't save the radio: ") + ex.Message, "OwnWave"); }
                RefreshRadios();
            }
        }

        void RemoveRadio()
        {
            var r = Selected();
            if (r == null) return;
            int own = RadioInfo.CountAudio(r.Folder, true);
            string msg = own > 0
                ? L.T("Quitar la radio \"", "Remove the radio \"") + r.Name + L.T("\"?\n\nEsa carpeta tiene ", "\"?\n\nThat folder has ") + own + L.T(" temas adentro, asi que la carpeta va a la Papelera de reciclaje (de ahi se puede recuperar).", " songs inside, so the folder goes to the Recycle Bin (you can restore it from there).")
                : L.T("Quitar la radio \"", "Remove the radio \"") + r.Name + L.T("\"?\n\nTu musica no se toca: solo se quita la radio (va a la Papelera de reciclaje).", "\"?\n\nYour music isn't touched: only the radio is removed (it goes to the Recycle Bin).");
            if (MessageBox.Show(this, msg, "OwnWave", MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
            try
            {
                Microsoft.VisualBasic.FileIO.FileSystem.DeleteDirectory(r.Folder,
                    Microsoft.VisualBasic.FileIO.UIOption.OnlyErrorDialogs, Microsoft.VisualBasic.FileIO.RecycleOption.SendToRecycleBin);
                Status(L.T("Radio quitada", "Radio removed"), true);
            }
            catch (Exception ex) { MessageBox.Show(this, L.T("No se pudo quitar: ", "Couldn't remove: ") + ex.Message, "OwnWave"); }
            RefreshRadios();
        }

        // ---------------- Opciones
        void BuildOptions(Panel p)
        {
            UI.Label(p, L.T("Opciones", "Options"), 36, 28, UI.H1, Theme.Text);
            UI.Label(p, L.T("Tambien se cambian en el juego, en el menu (Num /).", "You can also change these in game, in the menu (Num /)."), 38, 70, UI.Body, Theme.Dim);

            var a = UI.Card(p, 36, 110, 368, 300);
            UI.Label(a, L.T("Musica", "Music"), 22, 18, UI.H2, Theme.Text);
            UI.Label(a, L.T("Volumen", "Volume"), 22, 56, UI.Body, Theme.Dim);
            volume = new Slider { Left = 16, Top = 78, Width = 262, Height = 32, Minimum = 0, Maximum = 100 };
            a.Controls.Add(volume);
            volumeLbl = UI.Label(a, "30", 290, 84, UI.H2, Theme.Text);
            volume.ValueChanged += (s, e) => volumeLbl.Text = volume.Value.ToString();
            onStart = UI.Check(a, L.T("Arranca prendida", "Starts turned on"), 22, 140);
            shuffle = UI.Check(a, L.T("Orden aleatorio", "Shuffle"), 22, 170);
            repeat = UI.Check(a, L.T("Repetir el tema", "Repeat song"), 22, 200);
            UI.Label(a, L.T("App que maneja \"App de musica\"", "App controlled by the \"Music app\" radio"), 22, 236, UI.Small, Theme.Dim);
            appCombo = UI.Combo(a, 22, 258, 320, AppLabels);

            var b = UI.Card(p, 418, 110, 368, 300);
            UI.Label(b, L.T("Tarjeta en pantalla", "On-screen card"), 22, 18, UI.H2, Theme.Text);
            showCard = UI.Check(b, L.T("Mostrar la tarjeta al cambiar de tema", "Show the card when the song changes"), 22, 54);
            cardImage = UI.Check(b, L.T("Con la caratula", "With the cover"), 22, 84);
            cardPinned = UI.Check(b, L.T("Reproductor fijo en pantalla", "Pinned player on screen"), 22, 114);
            UI.Label(b, L.T("Estilo", "Style"), 22, 152, UI.Body, Theme.Dim);
            cardStyle = UI.Combo(b, 130, 148, 210, new[] { L.T("Vidrio (Mica)", "Glass (Mica)"), "Spotify" });
            UI.Label(b, L.T("Posicion", "Position"), 22, 188, UI.Body, Theme.Dim);
            cardPos = UI.Combo(b, 130, 184, 210, new[] { L.T("Arriba a la izquierda", "Top left"), L.T("Arriba a la derecha", "Top right"), L.T("Abajo a la izquierda", "Bottom left"), L.T("Abajo a la derecha", "Bottom right") });
            UI.Label(b, L.T("Tamano", "Size"), 22, 224, UI.Body, Theme.Dim);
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

            var sp = UI.Card(p, 418, 428, 368, 182);
            spCard = sp;
            UI.Label(sp, L.T("Sonido en el juego", "In-game sound"), 22, 16, UI.H2, Theme.Text);
            evenVol = UI.Check(sp, L.T("Volumen parejo entre temas", "Even volume across songs"), 22, 48);
            UI.Label(sp, L.T("Alcance desde afuera (m)", "Outside range (m)"), 22, 82, UI.Body, Theme.Dim);
            spatialRange = new Stepper { Left = 220, Top = 74, Width = 120, Minimum = 5, Maximum = 200, Font = UI.Body };
            sp.Controls.Add(spatialRange);
            captureApps = UI.Check(sp, L.T("Spotify / App de musica por el mod", "Route Spotify / Music app through mod"), 22, 108);
            UI.Label(sp, L.T("Salida muda", "Silent output"), 22, 138, UI.Small, Theme.Dim);
            sinkName = UI.Text(sp, 118, 133, 222);
            sinkStatus = UI.Label(sp, "", 22, 158, UI.Small, Theme.Dim);
            vbBtn = UI.Button(sp, L.T("Descargar VB-Cable", "Download VB-Cable"), 22, 180, 178, false, (s, e) =>
            {
                try { Process.Start("https://vb-audio.com/Cable/"); } catch { }
            });
            vbBtn.Height = 32;
            vbBtn.Visible = false;
            captureApps.CheckedChanged += (s, e) => UpdateSinkStatus();
            sinkName.TextChanged += (s, e) => UpdateSinkStatus();
        }

        // ---------------- Teclas
        void BuildKeys(Panel p)
        {
            UI.Label(p, L.T("Teclas", "Keys"), 36, 28, UI.H1, Theme.Text);
            UI.Label(p, L.T("Por defecto todo esta en el pad numerico (con Bloq Num prendido).", "By default everything is on the numpad (with Num Lock on)."), 38, 70, UI.Body, Theme.Dim);
            var c = UI.Card(p, 36, 110, 750, 420);
            for (int i = 0; i < 12; i++)
            {
                int col = i / 6, row = i % 6;
                int x = 26 + col * 370, y = 26 + row * 62;
                UI.Label(c, BindLabel[i], x, y + 4, UI.Body, Theme.Text);
                keyCombos[i] = UI.Combo(c, x + 170, y, 160, KeyNames);
            }
            UI.Button(p, L.T("Volver a las de fabrica", "Restore defaults"), 36, 548, 210, false, (s, e) =>
            {
                for (int i = 0; i < 12; i++) keyCombos[i].SelectedIndex = Array.IndexOf(KeyCodes, BindDefault[i]);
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

            volume.Value = Math.Max(0, Math.Min(100, Ini.ReadInt(f, "volumen", 30)));
            onStart.Checked = Ini.ReadInt(f, "encendida_al_inicio", 1) != 0;
            shuffle.Checked = Ini.ReadInt(f, "aleatorio", 1) != 0;
            repeat.Checked = Ini.ReadInt(f, "repetir_tema", 0) != 0;
            string appIni = Ini.Read(f, "app", "").ToLowerInvariant();
            if (appIni == "chrome" || appIni == "msedge") appIni = "youtube";  // antes se elegia el navegador
            int ai = Array.IndexOf(AppIds, appIni);
            appCombo.SelectedIndex = ai < 0 ? AppIds.Length - 1 : ai;
            showCard.Checked = Ini.ReadInt(f, "mostrar_tarjeta", 1) != 0;
            cardImage.Checked = Ini.ReadInt(f, "tarjeta_imagen", 1) != 0;
            cardPinned.Checked = Ini.ReadInt(f, "tarjeta_fija", 0) != 0;
            cardStyle.SelectedIndex = Ini.Read(f, "tarjeta_estilo", "vidrio").ToLowerInvariant() == "spotify" ? 1 : 0;
            cardPos.SelectedIndex = Math.Max(0, Math.Min(3, Ini.ReadInt(f, "tarjeta_posicion", 0)));
            cardSize.SelectedIndex = Math.Max(0, Math.Min(2, Ini.ReadInt(f, "tarjeta_tamano", 1)));
            cardSecs.Value = Math.Max(2, Math.Min(30, Ini.ReadInt(f, "tarjeta_segundos", 6)));
            evenVol.Checked = Ini.ReadInt(f, "ow2_volumen_parejo", 1) != 0;
            spatialRange.Value = Math.Max(5, Math.Min(200, Ini.ReadInt(f, "ow2_distancia", 35)));
            captureApps.Checked = Ini.ReadInt(f, "ow2_apps", 1) != 0;
            sinkName.Text = Ini.Read(f, "ow2_salida_muda", "CABLE Input");
            UpdateSinkStatus();
            for (int i = 0; i < 12; i++)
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
                foreach (var cb in new[] { onStart, shuffle, repeat, showCard, cardImage, cardPinned, evenVol, captureApps }) cb.CheckedChanged += dirty;
                foreach (var co in new[] { appCombo, cardStyle, cardPos, cardSize }) co.SelectedIndexChanged += dirty;
                foreach (var co in keyCombos) co.SelectedIndexChanged += dirty;
                cardSecs.ValueChanged += dirty;
                spatialRange.ValueChanged += dirty;
                sinkName.TextChanged += dirty;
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
            if (inst == null || !File.Exists(inst.IniPath)) { MessageBox.Show(this, L.T("Primero instala OwnWave.", "Install OwnWave first."), "OwnWave"); return; }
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
                Ini.Write(f, "volumen", volume.Value.ToString());
                Ini.Write(f, "encendida_al_inicio", onStart.Checked ? "1" : "0");
                Ini.Write(f, "aleatorio", shuffle.Checked ? "1" : "0");
                Ini.Write(f, "repetir_tema", repeat.Checked ? "1" : "0");
                Ini.Write(f, "app", AppIds[Math.Max(0, appCombo.SelectedIndex)]);
                Ini.Write(f, "mostrar_tarjeta", showCard.Checked ? "1" : "0");
                Ini.Write(f, "tarjeta_imagen", cardImage.Checked ? "1" : "0");
                Ini.Write(f, "tarjeta_fija", cardPinned.Checked ? "1" : "0");
                Ini.Write(f, "tarjeta_estilo", cardStyle.SelectedIndex == 1 ? "spotify" : "vidrio");
                Ini.Write(f, "tarjeta_posicion", cardPos.SelectedIndex.ToString());
                Ini.Write(f, "tarjeta_tamano", cardSize.SelectedIndex.ToString());
                Ini.Write(f, "tarjeta_segundos", cardSecs.Value.ToString());
                Ini.Write(f, "ow2_volumen_parejo", evenVol.Checked ? "1" : "0");
                Ini.Write(f, "ow2_distancia", spatialRange.Value.ToString());
                Ini.Write(f, "ow2_apps", captureApps.Checked ? "1" : "0");
                Ini.Write(f, "ow2_salida_muda", sinkName.Text.Trim());
                for (int i = 0; i < 12; i++)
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
        void ScreenShot(string dir, string name)
        {
            var b = Bounds;
            using (var bmp = new Bitmap(b.Width, b.Height))
            {
                using (var g = Graphics.FromImage(bmp)) g.CopyFromScreen(b.Location, Point.Empty, b.Size);
                bmp.Save(Path.Combine(dir, name + ".png"), System.Drawing.Imaging.ImageFormat.Png);
            }
        }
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
            for (int i = 0; i < pages.Count; i++)
            {
                ShowPage(i);
                Wait(120);
                if (i == 1) SaveShot(outDir, "transicion");
                Wait(500);
                SaveShot(outDir, "pagina" + i);
            }
            ToggleSide();
            Wait(600);
            SaveShot(outDir, "panel_cerrado");
            ToggleSide();
            Wait(600);
            TopMost = true; Activate(); Wait(500);
            ScreenShot(outDir, "pantalla");
            TopMost = false;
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
                MessageBox.Show(this, L.T("Hay cambios sin guardar. Guardarlos?", "There are unsaved changes. Save them?"), "OwnWave", MessageBoxButtons.YesNo) == DialogResult.Yes)
                SaveAll(false);
            base.OnFormClosing(e);
        }
    }

    static class Program
    {
        public const string Version = "2.0.0";  // subirla en cada version que se pase (y AssemblyVersion arriba)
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
        // Prueba de los cargadores: carpeta vacia, con VISE, migracion desde version.dll o xinput1_4.dll, otro hid.dll, y ambos ocupados.
        static void LoaderTest(string outDir)
        {
            var log = new StringBuilder();
            Install.RadiosOverride = Path.Combine(outDir, "radios");
            string[] cases = { "vacia", "con_vise", "shvi_version", "shvi_xinput", "con_otro_hid", "ambos_ocupados" };
            foreach (var c in cases)
            {
                string d = Path.Combine(outDir, c);
                if (Directory.Exists(d)) Directory.Delete(d, true);
                Directory.CreateDirectory(d);
                File.WriteAllText(Path.Combine(d, "vodka.exe"), "x");
                if (c == "con_vise" || c == "ambos_ocupados") File.WriteAllText(Path.Combine(d, "xinput1_4.dll"), "VISE loader vise_core.dll");
                if (c == "shvi_version") File.Copy(Payload.PathOf("xinput1_4.dll"), Path.Combine(d, "version.dll"), true);
                if (c == "shvi_xinput") File.Copy(Payload.PathOf("xinput1_4.dll"), Path.Combine(d, "xinput1_4.dll"), true);
                if (c == "con_otro_hid" || c == "ambos_ocupados") File.WriteAllText(Path.Combine(d, "hid.dll"), "Otro mod hid");
                var inst = new Install { Dir = d };
                Func<string> state = () => "hid=" + Kind(Path.Combine(d, "hid.dll")) + " xinput1_4=" + Kind(Path.Combine(d, "xinput1_4.dll")) + " version=" + Kind(Path.Combine(d, "version.dll"));
                log.AppendLine("== " + c + " | antes: " + state());
                try
                {
                    inst.DoInstall(null);
                    log.AppendLine("   instalado: " + state() + " LoaderOk=" + inst.LoaderOk);
                    inst.DoUninstall(true);
                    log.AppendLine("   desinstalado: " + state());
                }
                catch (Exception ex) { log.AppendLine("   ERROR " + ex.Message); }
            }
            File.WriteAllText(Path.Combine(outDir, "loadertest.txt"), log.ToString(), Encoding.UTF8);
        }
        static string Kind(string p)
        {
            if (!File.Exists(p)) return "-";
            return Install.IsShviLoader(p) ? "shvi" : "otro";
        }

        static void SelfTest(string game, string outDir)
        {
            var log = new StringBuilder();
            try
            {
                var inst = new Install { Dir = game };
                log.AppendLine("detect=" + Install.LooksLikeGame(game));
                log.Append(inst.DoInstall(null));
                log.AppendLine("installed=" + inst.Installed + " uptodate=" + inst.UpToDate);
                string radios = Ini.Read(inst.IniPath, "carpeta_radios", "");
                log.AppendLine("radios=" + radios);
                string music = Path.Combine(outDir, "musica de prueba");
                Directory.CreateDirectory(music);
                File.WriteAllBytes(Path.Combine(music, "tema.mp3"), new byte[16]);
                var r = new RadioInfo { Folder = Path.Combine(radios, "Cumbia ñandú"), Name = "Cumbia ñandú", Type = "local", MusicDir = music, NewLogo = Path.Combine(inst.Plugins, "ownwave_portada.jpg") };
                r.Save();
                var y = new RadioInfo { Folder = Path.Combine(radios, "Mi YT"), Name = "Mi YT", Type = "youtube", App = "chrome", Link = "https://music.youtube.com/playlist?list=PLx" };
                y.Save();
                foreach (var d in Directory.GetDirectories(radios))
                {
                    var l = RadioInfo.Load(d);
                    log.AppendLine("radio: " + l.Name + " | " + l.Type + " | " + l.App + " | " + l.Describe() + " | logo=" + (l.Logo != null ? Path.GetFileName(l.Logo) : "-"));
                }
                // Pantallas.
                var f = new MainForm();
                f.CreateControl();
                f.Shoot(outDir);
                log.AppendLine("uninstall: " + inst.DoUninstall(true).Replace("\r\n", " "));
            }
            catch (Exception ex) { log.AppendLine("ERROR " + ex); }
            File.WriteAllText(Path.Combine(outDir, "test.txt"), log.ToString(), Encoding.UTF8);
        }
#endif
    }
}
