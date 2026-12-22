// Controles con el estilo del logo de OwnWave: fondo Mica, vidrio, degradé rosa -> violeta -> azul
// y animaciones suaves (hover, switches, la onda del logo, transiciones de pagina).
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace OwnWave
{
    // Idioma del programa: espanol o ingles (L.T("texto", "text")).
    static class L
    {
        public static bool En;
        public static string T(string es, string en) { return En ? en : es; }
    }

    // Iconos de Windows (Segoe Fluent Icons en Windows 11, Segoe MDL2 Assets en Windows 10).
    static class Glyphs
    {
        static Font font;
        public static Font Font
        {
            get
            {
                if (font == null)
                {
                    string name = "Segoe MDL2 Assets";
                    using (var fonts = new InstalledFontCollection())
                        foreach (var f in fonts.Families) if (f.Name == "Segoe Fluent Icons") { name = f.Name; break; }
                    font = new Font(name, 12f);
                }
                return font;
            }
        }
        public const string Menu = "", Install = "", Wheel = "", Radios = "", Options = "", Keys = "", Save = "";
    }

    // Transicion entre paginas: la vieja se desvanece y se corre, la nueva entra con un fundido.
    class PageTransition : Control
    {
        Bitmap from, to;
        int dir;
        float k;
        readonly Timer timer = new Timer { Interval = 15 };
        DateTime start;
        const double Ms = 280;
        public PageTransition()
        {
            SetStyle(ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.Opaque, true);
            timer.Tick += (s, e) =>
            {
                double t = (DateTime.Now - start).TotalMilliseconds / Ms;
                k = (float)(1 - Math.Pow(1 - Math.Min(1, t), 3));
                Invalidate();
                if (t >= 1) Finish();
            };
        }
        public void Run(Bitmap oldImg, Bitmap newImg, int direction)
        {
            WaveView.Hold((int)Ms + 60);
            Finish();
            from = oldImg; to = newImg; dir = direction; k = 0;
            Visible = true; BringToFront();
            start = DateTime.Now;
            timer.Start();
        }
        void Finish()
        {
            timer.Stop();
            Visible = false;
            if (from != null) { from.Dispose(); from = null; }
            if (to != null) { to.Dispose(); to = null; }
        }
        static void DrawFaded(Graphics g, Bitmap b, float x, float alpha)
        {
            var cm = new System.Drawing.Imaging.ColorMatrix { Matrix33 = Math.Max(0f, Math.Min(1f, alpha)) };
            using (var ia = new System.Drawing.Imaging.ImageAttributes())
            {
                ia.SetColorMatrix(cm);
                g.DrawImage(b, new Rectangle((int)x, 0, b.Width, b.Height), 0, 0, b.Width, b.Height, GraphicsUnit.Pixel, ia);
            }
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            if (from == null || to == null) return;
            var g = e.Graphics;
            g.CompositingQuality = CompositingQuality.HighSpeed;
            g.InterpolationMode = InterpolationMode.NearestNeighbor;
            g.DrawImageUnscaled(from, 0, 0);          // la pagina vieja...
            DrawFaded(g, to, dir * 48 * (1 - k), k);  // ...y la nueva entra deslizandose con un fundido
        }
        protected override void Dispose(bool disposing) { if (disposing) { Finish(); timer.Dispose(); } base.Dispose(disposing); }
    }

    static class Brand
    {
        public static readonly Color Pink = Color.FromArgb(236, 47, 134);
        public static readonly Color Purple = Color.FromArgb(177, 58, 214);
        public static readonly Color Violet = Color.FromArgb(125, 68, 224);
        public static readonly Color Blue = Color.FromArgb(79, 79, 224);
        public static readonly Color Base = Color.FromArgb(14, 13, 22);

        public static Color A(Color c, int a) { return Color.FromArgb(Math.Max(0, Math.Min(255, a)), c.R, c.G, c.B); }

        public static Color Lerp(Color a, Color b, float t)
        {
            t = Math.Max(0f, Math.Min(1f, t));
            return Color.FromArgb((int)(a.A + (b.A - a.A) * t), (int)(a.R + (b.R - a.R) * t), (int)(a.G + (b.G - a.G) * t), (int)(a.B + (b.B - a.B) * t));
        }

        public static LinearGradientBrush Gradient(RectangleF r, int alpha)
        {
            if (r.Width < 1) r.Width = 1;
            if (r.Height < 1) r.Height = 1;
            var b = new LinearGradientBrush(new RectangleF(r.X - 1, r.Y, r.Width + 2, r.Height), Pink, Blue, 0f);
            var cb = new ColorBlend();
            cb.Colors = new[] { A(Pink, alpha), A(Purple, alpha), A(Violet, alpha), A(Blue, alpha) };
            cb.Positions = new[] { 0f, 0.45f, 0.75f, 1f };
            b.InterpolationColors = cb;
            return b;
        }

        public static GraphicsPath Round(RectangleF r, float rad)
        {
            var p = new GraphicsPath();
            float d = Math.Min(rad * 2, Math.Min(r.Width, r.Height));
            if (d < 1) { p.AddRectangle(r); return p; }
            p.AddArc(r.X, r.Y, d, d, 180, 90);
            p.AddArc(r.Right - d, r.Y, d, d, 270, 90);
            p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90);
            p.AddArc(r.X, r.Bottom - d, d, d, 90, 90);
            p.CloseFigure();
            return p;
        }

        public static void Smooth(Graphics g)
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
        }

        // Fondo estilo Mica: base oscura con manchas de color muy difuminadas (los colores del logo).
        public static Bitmap Mica(Size size)
        {
            int w = Math.Max(1, size.Width), h = Math.Max(1, size.Height);
            var small = new Bitmap(96, 64);
            using (var g = Graphics.FromImage(small))
            {
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.Clear(Base);
                Blob(g, 10, 4, 52, 40, A(Pink, 120));
                Blob(g, 92, 10, 50, 38, A(Blue, 110));
                Blob(g, 60, 66, 60, 34, A(Violet, 105));
                Blob(g, 0, 64, 40, 30, A(Purple, 80));
            }
            var bmp = new Bitmap(w, h);
            using (var g = Graphics.FromImage(bmp))
            {
                g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                g.PixelOffsetMode = PixelOffsetMode.HighQuality;
                g.DrawImage(small, new Rectangle(-w / 10, -h / 10, w + w / 5, h + h / 5));
                using (var veil = new SolidBrush(Color.FromArgb(150, 12, 11, 19))) g.FillRectangle(veil, 0, 0, w, h);
                // grano muy suave para que no se vean bandas
                var rnd = new Random(7);
                using (var dot = new SolidBrush(Color.FromArgb(6, 255, 255, 255)))
                    for (int i = 0; i < w * h / 90; i++) g.FillRectangle(dot, rnd.Next(w), rnd.Next(h), 1, 1);
            }
            small.Dispose();
            return bmp;
        }

        static void Blob(Graphics g, float cx, float cy, float rx, float ry, Color c)
        {
            using (var p = new GraphicsPath())
            {
                p.AddEllipse(cx - rx, cy - ry, rx * 2, ry * 2);
                using (var br = new PathGradientBrush(p))
                {
                    br.CenterColor = c;
                    br.SurroundColors = new[] { Color.FromArgb(0, c.R, c.G, c.B) };
                    g.FillPath(br, p);
                }
            }
        }
    }

    // Anima un valor 0..1 hacia un objetivo con un timer propio (se apaga solo al llegar).
    class Tween
    {
        public float Value, Target;
        readonly Timer timer = new Timer { Interval = 15 };
        readonly Control owner;
        public float Speed = 0.14f;
        public Tween(Control c)
        {
            owner = c;
            timer.Tick += (s, e) =>
            {
                float d = Target - Value;
                if (Math.Abs(d) < 0.01f) { Value = Target; timer.Stop(); }
                else Value += d * Speed * 1.6f;
                owner.Invalidate();
            };
        }
        public void To(float t) { Target = t; if (!timer.Enabled) timer.Start(); }
        public void Set(float t) { Target = Value = t; owner.Invalidate(); }
    }

    // Base: control que se pinta sobre el fondo del padre (transparente de verdad para WinForms).
    class Clear : Panel
    {
        public Clear()
        {
            SetStyle(ControlStyles.SupportsTransparentBackColor | ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint |
                     ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
            BackColor = Color.Transparent;
        }
    }

    // Tarjeta de vidrio.
    class Glass : Clear
    {
        public int Radius = 16;
        public int Tint = 14;
        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            Brand.Smooth(g);
            var r = new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f);
            using (var p = Brand.Round(r, Radius))
            {
                using (var fill = new SolidBrush(Color.FromArgb(Tint, 255, 255, 255))) g.FillPath(fill, p);
                using (var top = new LinearGradientBrush(new RectangleF(0, 0, Width, Math.Max(2, Height)), Color.FromArgb(16, 255, 255, 255), Color.FromArgb(0, 255, 255, 255), 90f))
                    g.FillPath(top, p);
                using (var pen = new Pen(Color.FromArgb(30, 255, 255, 255), 1f)) g.DrawPath(pen, p);
            }
            base.OnPaint(e);
        }
    }

    // Boton: primario con el degradé del logo, secundario de vidrio. Hover y clic animados.
    class GlowButton : Button
    {
        public bool Primary;
        public string Glyph;  // icono a la izquierda; con el boton angosto se ve solo el icono
        bool dot;
        public bool Dot { get { return dot; } set { dot = value; Invalidate(); } }  // puntito de "hay algo nuevo"
        readonly Tween hover;
        bool down;
        public GlowButton()
        {
            SetStyle(ControlStyles.SupportsTransparentBackColor | ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint |
                     ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
            BackColor = Color.Transparent;
            FlatStyle = FlatStyle.Flat;
            FlatAppearance.BorderSize = 0;
            Cursor = Cursors.Hand;
            hover = new Tween(this);
        }
        protected override void OnMouseEnter(EventArgs e) { hover.To(1); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { hover.To(0); down = false; base.OnMouseLeave(e); }
        protected override void OnMouseDown(MouseEventArgs e) { down = true; Invalidate(); base.OnMouseDown(e); }
        protected override void OnMouseUp(MouseEventArgs e) { down = false; Invalidate(); base.OnMouseUp(e); }
        protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }
        protected override bool ShowFocusCues { get { return false; } }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            base.OnPaintBackground(e);
            Brand.Smooth(g);
            float h = hover.Value;
            int alpha = Enabled ? 255 : 90;
            var r = new RectangleF(3, 3, Width - 7, Height - 7);
            if (down) r.Offset(0, 1);
            if (Primary)
            {
                // resplandor
                for (int i = 3; i >= 1; i--)
                    using (var p = Brand.Round(RectangleF.Inflate(r, i, i), 10 + i))
                    using (var br = Brand.Gradient(r, (int)((14 + 26 * h) / i * (Enabled ? 1 : 0))))
                        g.FillPath(br, p);
                using (var p = Brand.Round(r, 10))
                {
                    using (var br = Brand.Gradient(r, alpha)) g.FillPath(br, p);
                    using (var sheen = new LinearGradientBrush(r, Color.FromArgb((int)(40 + 30 * h), 255, 255, 255), Color.FromArgb(0, 255, 255, 255), 90f))
                        g.FillPath(sheen, p);
                    if (down) using (var dk = new SolidBrush(Color.FromArgb(40, 0, 0, 0))) g.FillPath(dk, p);
                }
            }
            else
            {
                using (var p = Brand.Round(r, 10))
                {
                    using (var fill = new SolidBrush(Color.FromArgb((int)((18 + 18 * h) * alpha / 255), 255, 255, 255))) g.FillPath(fill, p);
                    using (var pen = new Pen(Brand.Lerp(Color.FromArgb(40, 255, 255, 255), Brand.A(Brand.Purple, 200), h), 1f)) g.DrawPath(pen, p);
                }
            }
            bool iconOnly = Glyph != null && Width < 90;
            var white = Color.FromArgb(alpha, 255, 255, 255);
            const TextFormatFlags mid = TextFormatFlags.VerticalCenter | TextFormatFlags.SingleLine;
            var all = Rectangle.Round(r);
            if (Glyph != null && !iconOnly)
            {
                TextRenderer.DrawText(g, Glyph, Glyphs.Font, new Rectangle(all.X + 8, all.Y, 28, all.Height), white, mid | TextFormatFlags.HorizontalCenter);
                TextRenderer.DrawText(g, Text, Font, new Rectangle(all.X + 40, all.Y, all.Width - 42, all.Height), white, mid | TextFormatFlags.Left | TextFormatFlags.EndEllipsis);
            }
            else TextRenderer.DrawText(g, iconOnly ? Glyph : Text, iconOnly ? Glyphs.Font : Font, all, white, mid | TextFormatFlags.HorizontalCenter);
            if (dot)
            {
                float cx = iconOnly ? r.Right - 8 : r.Right - 16, cy = iconOnly ? r.Y + 8 : r.Y + r.Height / 2;
                using (var halo = new SolidBrush(Brand.A(Brand.Pink, 70))) g.FillEllipse(halo, cx - 7, cy - 7, 14, 14);
                using (var core = new SolidBrush(Brand.Pink)) g.FillEllipse(core, cx - 4, cy - 4, 8, 8);
            }
        }
    }

    // Item del menu lateral: icono + texto. La marca del elegido la dibuja el panel (se desliza entre items).
    class NavItem : Clear
    {
        readonly Tween hover, sel;
        bool selected;
        public string Glyph = "";
        public NavItem()
        {
            hover = new Tween(this);
            sel = new Tween(this) { Speed = 0.1f };
            Cursor = Cursors.Hand;
        }
        public bool Selected { get { return selected; } set { selected = value; if (IsHandleCreated && Visible) sel.To(value ? 1 : 0); else sel.Set(value ? 1 : 0); } }
        protected override void OnMouseEnter(EventArgs e) { hover.To(1); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { hover.To(0); base.OnMouseLeave(e); }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            Brand.Smooth(g);
            float s = sel.Value, h = hover.Value;
            if (h > 0.01f)
                using (var p = Brand.Round(new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f), 10))
                using (var fill = new SolidBrush(Color.FromArgb((int)(12 * h * (1 - s)), 255, 255, 255)))
                    g.FillPath(fill, p);
            var tc = Brand.Lerp(Color.FromArgb(175, 172, 200), Color.White, Math.Max(s, h * 0.6f));
            // icono: con degradé cuando esta elegido
            var ir = new Rectangle(4, 0, 40, Height);
            TextRenderer.DrawText(g, Glyph, Glyphs.Font, ir, Brand.Lerp(tc, Brand.Lerp(Brand.Pink, Brand.Purple, 0.6f), s * 0.85f),
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
            if (Width > 70)
                TextRenderer.DrawText(g, Text, Font, new Rectangle(48, 0, Width - 50, Height), tc,
                    TextFormatFlags.VerticalCenter | TextFormatFlags.Left | TextFormatFlags.EndEllipsis | TextFormatFlags.SingleLine);
        }
    }

    // Switch (reemplaza al CheckBox).
    class Toggle : CheckBox
    {
        readonly Tween knob, hover;
        public Toggle()
        {
            SetStyle(ControlStyles.SupportsTransparentBackColor | ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint |
                     ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
            BackColor = Color.Transparent;
            AutoSize = false;
            Cursor = Cursors.Hand;
            knob = new Tween(this) { Speed = 0.16f };
            hover = new Tween(this);
        }
        protected override void OnCheckedChanged(EventArgs e) { if (IsHandleCreated) knob.To(Checked ? 1 : 0); else knob.Set(Checked ? 1 : 0); base.OnCheckedChanged(e); }
        protected override void OnCreateControl() { knob.Set(Checked ? 1 : 0); base.OnCreateControl(); }
        protected override void OnMouseEnter(EventArgs e) { hover.To(1); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { hover.To(0); base.OnMouseLeave(e); }
        protected override void OnTextChanged(EventArgs e) { Fit(); base.OnTextChanged(e); }
        protected override void OnFontChanged(EventArgs e) { Fit(); base.OnFontChanged(e); }
        protected override bool ShowFocusCues { get { return false; } }
        void Fit()
        {
            var sz = TextRenderer.MeasureText(Text, Font);
            Size = new Size(58 + sz.Width, Math.Max(28, sz.Height + 6));
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            base.OnPaintBackground(e);
            Brand.Smooth(g);
            float k = knob.Value;
            var track = new RectangleF(1, (Height - 22) / 2f, 42, 22);
            using (var p = Brand.Round(track, 11))
            {
                using (var off = new SolidBrush(Color.FromArgb((int)(36 + 16 * hover.Value), 255, 255, 255))) g.FillPath(off, p);
                if (k > 0.01f) using (var on = Brand.Gradient(track, (int)(255 * k))) g.FillPath(on, p);
                using (var pen = new Pen(Color.FromArgb((int)(60 * (1 - k)), 255, 255, 255))) g.DrawPath(pen, p);
            }
            float kx = track.X + 3 + (track.Width - 22) * k;
            using (var shadow = new SolidBrush(Color.FromArgb(50, 0, 0, 0))) g.FillEllipse(shadow, kx, track.Y + 4, 16, 16);
            using (var kb = new SolidBrush(Color.White)) g.FillEllipse(kb, kx, track.Y + 3, 16, 16);
            TextRenderer.DrawText(g, Text, Font, new Rectangle(54, 0, Width - 54, Height), Enabled ? Color.FromArgb(240, 240, 248) : Color.Gray,
                TextFormatFlags.VerticalCenter | TextFormatFlags.Left);
        }
    }

    // Opcion redonda (reemplaza al RadioButton).
    class Dot : RadioButton
    {
        readonly Tween on, hover;
        public Dot()
        {
            SetStyle(ControlStyles.SupportsTransparentBackColor | ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint |
                     ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
            BackColor = Color.Transparent;
            AutoSize = false;
            Cursor = Cursors.Hand;
            on = new Tween(this) { Speed = 0.18f };
            hover = new Tween(this);
        }
        protected override void OnCheckedChanged(EventArgs e) { if (IsHandleCreated) on.To(Checked ? 1 : 0); else on.Set(Checked ? 1 : 0); base.OnCheckedChanged(e); }
        protected override void OnMouseEnter(EventArgs e) { hover.To(1); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { hover.To(0); base.OnMouseLeave(e); }
        protected override void OnTextChanged(EventArgs e) { var sz = TextRenderer.MeasureText(Text, Font); Size = new Size(34 + sz.Width, 26); base.OnTextChanged(e); }
        protected override bool ShowFocusCues { get { return false; } }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            base.OnPaintBackground(e);
            Brand.Smooth(g);
            var c = new RectangleF(2, (Height - 18) / 2f, 18, 18);
            using (var ring = new Pen(Brand.Lerp(Color.FromArgb((int)(90 + 60 * hover.Value), 255, 255, 255), Brand.Purple, on.Value), 2f)) g.DrawEllipse(ring, c);
            if (on.Value > 0.01f)
            {
                float s = 10 * on.Value;
                var inner = new RectangleF(c.X + 9 - s / 2, c.Y + 9 - s / 2, s, s);
                using (var br = Brand.Gradient(inner, 255)) g.FillEllipse(br, inner);
            }
            TextRenderer.DrawText(g, Text, Font, new Rectangle(28, 0, Width - 28, Height), Color.FromArgb(240, 240, 248), TextFormatFlags.VerticalCenter | TextFormatFlags.Left);
        }
    }

    // Deslizador con el degradé del logo (reemplaza al TrackBar).
    class Slider : Clear
    {
        int value, min, max = 100;
        readonly Tween hover;
        bool drag;
        public event EventHandler ValueChanged;
        public Slider() { hover = new Tween(this); Cursor = Cursors.Hand; Height = 30; }
        public int Minimum { get { return min; } set { min = value; } }
        public int Maximum { get { return max; } set { max = value; } }
        public int TickFrequency { get; set; }
        public int Value
        {
            get { return value; }
            set
            {
                int v = Math.Max(min, Math.Min(max, value));
                if (v == this.value) return;
                this.value = v;
                Invalidate();
                if (ValueChanged != null) ValueChanged(this, EventArgs.Empty);
            }
        }
        float Frac { get { return max > min ? (value - min) / (float)(max - min) : 0; } }
        protected override void OnMouseEnter(EventArgs e) { hover.To(1); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { if (!drag) hover.To(0); base.OnMouseLeave(e); }
        protected override void OnMouseDown(MouseEventArgs e) { drag = true; Pick(e.X); base.OnMouseDown(e); }
        protected override void OnMouseMove(MouseEventArgs e) { if (drag) Pick(e.X); base.OnMouseMove(e); }
        protected override void OnMouseUp(MouseEventArgs e) { drag = false; if (!ClientRectangle.Contains(e.Location)) hover.To(0); base.OnMouseUp(e); }
        void Pick(int x) { Value = min + (int)Math.Round((x - 10) / (float)(Width - 20) * (max - min)); }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            Brand.Smooth(g);
            float cy = Height / 2f, x0 = 10, x1 = Width - 10, fx = x0 + (x1 - x0) * Frac;
            using (var p = Brand.Round(new RectangleF(x0, cy - 3, x1 - x0, 6), 3))
            using (var br = new SolidBrush(Color.FromArgb(40, 255, 255, 255))) g.FillPath(br, p);
            if (fx > x0 + 1)
                using (var p = Brand.Round(new RectangleF(x0, cy - 3, fx - x0, 6), 3))
                using (var br = Brand.Gradient(new RectangleF(x0, 0, x1 - x0, Height), 255)) g.FillPath(br, p);
            float kr = 8 + 2 * hover.Value;
            using (var glow = new SolidBrush(Brand.A(Brand.Purple, (int)(60 * hover.Value)))) g.FillEllipse(glow, fx - kr - 4, cy - kr - 4, (kr + 4) * 2, (kr + 4) * 2);
            using (var kb = new SolidBrush(Color.White)) g.FillEllipse(kb, fx - kr, cy - kr, kr * 2, kr * 2);
        }
    }

    // La onda del logo, animada muy suave (respira y se desplaza un poco).
    class WaveView : Clear
    {
        readonly Timer timer = new Timer { Interval = 33 };
        float t;
        public float Thickness = 1f;
        public float Flow = 0f;  // cuanto corre la onda de costado (0 = solo respira)
        // Mientras corre otra animacion (panel, cambio de pagina) las ondas se quedan quietas: asi no le roban cuadros.
        static DateTime holdUntil;
        public static void Hold(int ms) { var u = DateTime.Now.AddMilliseconds(ms); if (u > holdUntil) holdUntil = u; }
        public WaveView()
        {
            timer.Tick += (s, e) => { if (DateTime.Now < holdUntil) return; t += 0.033f; Invalidate(); };
            timer.Start();
        }
        protected override void Dispose(bool disposing) { if (disposing) timer.Dispose(); base.Dispose(disposing); }

        PointF[] Curve(float ampMul, float shift, float yOff)
        {
            var pts = new PointF[64];
            float w = Width - 16, h = Height, cy = h * 0.52f + yOff, amp = h * 0.30f * ampMul * (1f + 0.06f * (float)Math.Sin(t * 1.3));
            for (int i = 0; i < pts.Length; i++)
            {
                float x = i / (float)(pts.Length - 1);
                float arg = (float)(2 * Math.PI * (x - 0.5) * 1.66) + shift + 0.18f * (float)Math.Sin(t * 0.9) - t * Flow;
                pts[i] = new PointF(8 + x * w, cy - amp * (0.62f + 0.38f * (float)Math.Sin(Math.PI * x)) * (float)Math.Cos(arg));
            }
            return pts;
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            Brand.Smooth(g);
            float h = Height * Thickness;
            var area = new RectangleF(0, 0, Width, Height);
            // ondas de atras
            DrawCurve(g, Curve(0.72f, -0.7f, -h * 0.02f), area, h * 0.07f, 110);
            DrawCurve(g, Curve(0.6f, -1.0f, h * 0.03f), area, h * 0.05f, 70);
            // resplandor + cinta
            var main = Curve(1f, 0f, 0f);
            DrawCurve(g, main, area, h * 0.20f, 22);
            DrawCurve(g, main, area, h * 0.13f, 40);
            DrawCurve(g, main, area, h * 0.095f, 255);
            // filo blanco
            var shine = new PointF[main.Length];
            for (int i = 0; i < main.Length; i++) shine[i] = new PointF(main[i].X, main[i].Y - h * 0.018f);
            using (var br = new LinearGradientBrush(area, Color.White, Color.White, 0f))
            {
                var cb = new ColorBlend();
                cb.Colors = new[] { Color.FromArgb(30, 255, 255, 255), Color.FromArgb(240, 255, 255, 255), Color.White, Color.FromArgb(230, 255, 255, 255), Color.FromArgb(20, 255, 255, 255) };
                cb.Positions = new[] { 0f, 0.25f, 0.5f, 0.8f, 1f };
                br.InterpolationColors = cb;
                using (var pen = new Pen(br, Math.Max(1.2f, h * 0.03f)) { StartCap = LineCap.Round, EndCap = LineCap.Round })
                    g.DrawCurve(pen, Trim(shine, 3));
            }
        }

        static PointF[] Trim(PointF[] p, int n)
        {
            var o = new PointF[p.Length - 2 * n];
            Array.Copy(p, n, o, 0, o.Length);
            return o;
        }

        static void DrawCurve(Graphics g, PointF[] pts, RectangleF area, float width, int alpha)
        {
            using (var br = Brand.Gradient(area, alpha))
            using (var pen = new Pen(br, Math.Max(1f, width)) { StartCap = LineCap.Round, EndCap = LineCap.Round, LineJoin = LineJoin.Round })
                g.DrawCurve(pen, pts);
        }
    }

    // Formulario con fondo Mica, barra de titulo oscura y esquinas redondeadas (Windows 11).
    class MicaForm : Form
    {
        Bitmap bg;
        [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int value, int size);

        public MicaForm()
        {
            SetStyle(ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint | ControlStyles.ResizeRedraw, true);
            BackColor = Brand.Base;
        }
        protected override CreateParams CreateParams
        {
            get { var cp = base.CreateParams; cp.ExStyle |= 0x02000000; return cp; } // WS_EX_COMPOSITED: sin parpadeo
        }
        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            try
            {
                int on = 1; DwmSetWindowAttribute(Handle, 20, ref on, 4);           // barra de titulo oscura
                int round = 2; DwmSetWindowAttribute(Handle, 33, ref round, 4);     // esquinas redondeadas
                int caption = Brand.Base.R | (Brand.Base.G << 8) | (Brand.Base.B << 16);
                DwmSetWindowAttribute(Handle, 35, ref caption, 4);                  // color de la barra = el del fondo
                int border = 0x00402A3A; DwmSetWindowAttribute(Handle, 34, ref border, 4);
            }
            catch { }
        }
        // Sin la barra de Windows: toda la ventana es area propia (la sombra, el borde y las esquinas de Windows siguen).
        [StructLayout(LayoutKind.Sequential)] struct RECT { public int L, T, R, B; }
        protected override void WndProc(ref Message m)
        {
            if (m.Msg == 0x83 && m.WParam != IntPtr.Zero)  // WM_NCCALCSIZE
            {
                if (WindowState == FormWindowState.Maximized)
                {
                    var wa = Screen.FromHandle(Handle).WorkingArea;
                    var r = new RECT { L = wa.Left, T = wa.Top, R = wa.Right, B = wa.Bottom };
                    Marshal.StructureToPtr(r, m.LParam, false);
                }
                m.Result = IntPtr.Zero;
                return;
            }
            if (m.Msg == 0x317) m.LParam = (IntPtr)((long)m.LParam & ~2L);  // WM_PRINT: sin dibujar el marco viejo (capturas y transiciones)
            base.WndProc(ref m);
        }
        protected override void OnPaintBackground(PaintEventArgs e)
        {
            if (bg == null || bg.Size != ClientSize)
            {
                if (bg != null) bg.Dispose();
                bg = Brand.Mica(ClientSize);
            }
            e.Graphics.DrawImageUnscaled(bg, 0, 0);
        }
        protected override void Dispose(bool disposing) { if (disposing && bg != null) bg.Dispose(); base.Dispose(disposing); }
    }

    // Mover la ventana arrastrando un control (barra de titulo propia).
    static class Window
    {
        [DllImport("user32.dll")] static extern bool ReleaseCapture();
        [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h, int msg, IntPtr w, IntPtr l);
        public static void ToggleMax(Form f) { f.WindowState = f.WindowState == FormWindowState.Maximized ? FormWindowState.Normal : FormWindowState.Maximized; }
        public static void Draggable(Control c, Form f, bool canMax)
        {
            c.MouseDown += (s, e) =>
            {
                if (e.Button != MouseButtons.Left) return;
                if (e.Clicks == 2) { if (canMax) ToggleMax(f); return; }
                ReleaseCapture();
                SendMessage(f.Handle, 0xA1, (IntPtr)2, IntPtr.Zero);  // WM_NCLBUTTONDOWN en HTCAPTION
            };
        }
    }

    // Boton de la barra de titulo (minimizar, maximizar, cerrar).
    class CaptionButton : Clear
    {
        public string Glyph;
        public bool IsClose;
        readonly Tween hover;
        bool down;
        public CaptionButton() { hover = new Tween(this); hover.Speed = 0.25f; Width = 46; Height = 34; }
        protected override void OnMouseEnter(EventArgs e) { hover.To(1); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { hover.To(0); down = false; base.OnMouseLeave(e); }
        protected override void OnMouseDown(MouseEventArgs e) { down = true; Invalidate(); base.OnMouseDown(e); }
        protected override void OnMouseUp(MouseEventArgs e) { down = false; Invalidate(); base.OnMouseUp(e); }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            Brand.Smooth(g);
            float h = hover.Value;
            if (h > 0.01f)
            {
                var r = new RectangleF(0, 0, Width, Height);
                if (IsClose)
                    using (var br = new LinearGradientBrush(r, Brand.A(Brand.Pink, (int)(230 * h)), Brand.A(Brand.Purple, (int)(230 * h)), 0f))
                        g.FillRectangle(br, r);
                else
                    using (var br = new SolidBrush(Color.FromArgb((int)((down ? 34 : 20) * h), 255, 255, 255))) g.FillRectangle(br, r);
            }
            var c = Brand.Lerp(Color.FromArgb(200, 198, 220), Color.White, h);
            using (var f = new Font(Glyphs.Font.FontFamily, 7.5f))
                TextRenderer.DrawText(g, Glyph, f, ClientRectangle, c, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
        }
    }

    // Barra de titulo propia: se arrastra, doble clic maximiza, botones a la derecha.
    class TitleBar : Clear
    {
        readonly Form form;
        readonly List<CaptionButton> buttons = new List<CaptionButton>();
        CaptionButton max;
        public string Title = "";
        public TitleBar(Form f, bool canMin, bool canMax)
        {
            form = f;
            Height = 36;
            Dock = DockStyle.Top;
            Add("", true, (s, e) => form.Close());
            if (canMax) max = Add("", false, (s, e) => Window.ToggleMax(form));
            if (canMin) Add("", false, (s, e) => form.WindowState = FormWindowState.Minimized);
            Window.Draggable(this, form, canMax);
            form.Resize += (s, e) =>
            {
                if (max == null) return;
                max.Glyph = form.WindowState == FormWindowState.Maximized ? "" : "";
                max.Invalidate();
            };
        }
        CaptionButton Add(string glyph, bool close, EventHandler click)
        {
            var b = new CaptionButton { Glyph = glyph, IsClose = close };
            b.Click += click;
            buttons.Add(b);
            Controls.Add(b);
            return b;
        }
        protected override void OnLayout(LayoutEventArgs e)
        {
            base.OnLayout(e);
            int x = Width;
            foreach (var b in buttons) { x -= b.Width; b.SetBounds(x, 0, b.Width, Height); }
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            if (Title.Length == 0) return;
            using (var f = new Font("Segoe UI", 9f))
                TextRenderer.DrawText(e.Graphics, Title, f, new Rectangle(18, 0, Width - 200, Height), Color.FromArgb(185, 182, 210),
                                      TextFormatFlags.VerticalCenter | TextFormatFlags.Left | TextFormatFlags.EndEllipsis);
        }
    }

    static class FieldLook
    {
        // Caja redondeada de los campos (texto, listas, numeros).
        public static void Paint(Graphics g, Size size, float hover, bool focus)
        {
            Brand.Smooth(g);
            var r = new RectangleF(0.5f, 0.5f, size.Width - 1.5f, size.Height - 1.5f);
            using (var p = Brand.Round(r, 8))
            {
                using (var fill = new SolidBrush(Brand.Lerp(Theme.Field, Color.FromArgb(44, 40, 64), hover))) g.FillPath(fill, p);
                if (focus)
                    using (var br = new LinearGradientBrush(r, Brand.Pink, Brand.Blue, 0f))
                    using (var pen = new Pen(br, 1.4f)) g.DrawPath(pen, p);
                else
                    using (var pen = new Pen(Color.FromArgb((int)(26 + 30 * hover), 255, 255, 255))) g.DrawPath(pen, p);
            }
        }
    }

    // Campo de texto: un TextBox sin borde dentro de una caja redondeada.
    class FieldBox : Clear
    {
        public readonly TextBox Box;
        readonly Tween hover;
        public FieldBox(Font font)
        {
            hover = new Tween(this);
            Box = new TextBox { BorderStyle = BorderStyle.None, BackColor = Theme.Field, ForeColor = Theme.Text, Font = font };
            Controls.Add(Box);
            Height = Box.PreferredHeight + 14;
            Cursor = Cursors.IBeam;
            Box.GotFocus += (s, e) => Invalidate();
            Box.LostFocus += (s, e) => Invalidate();
            Box.MouseEnter += (s, e) => { hover.To(1); };
            Box.MouseLeave += (s, e) => { if (!ClientRectangle.Contains(PointToClient(MousePosition))) hover.To(0); };
            Click += (s, e) => Box.Focus();
        }
        protected override void OnMouseEnter(EventArgs e) { hover.To(1); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { if (!Box.ClientRectangle.Contains(Box.PointToClient(MousePosition))) hover.To(0); base.OnMouseLeave(e); }
        protected override void OnLayout(LayoutEventArgs e)
        {
            base.OnLayout(e);
            Box.SetBounds(11, (Height - Box.Height) / 2, Width - 22, Box.Height);
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            // el TextBox es opaco: su color sigue al de la caja
            var c = Brand.Lerp(Theme.Field, Color.FromArgb(44, 40, 64), hover.Value);
            if (Box.BackColor != c) Box.BackColor = c;
            FieldLook.Paint(e.Graphics, Size, hover.Value, Box.Focused);
        }
    }

    // Lista desplegable con la caja redondeada y una flechita.
    class DarkCombo : ComboBox
    {
        readonly Tween hover;
        public DarkCombo()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.AllPaintingInWmPaint |
                     ControlStyles.SupportsTransparentBackColor | ControlStyles.ResizeRedraw, true);
            hover = new Tween(this);
            DropDownStyle = ComboBoxStyle.DropDownList;
            DrawMode = DrawMode.OwnerDrawFixed;
            ItemHeight = 26;
            FlatStyle = FlatStyle.Flat;
            BackColor = Theme.Field;
            ForeColor = Theme.Text;
            Cursor = Cursors.Hand;
        }
        protected override void OnMouseEnter(EventArgs e) { hover.To(1); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { hover.To(0); base.OnMouseLeave(e); }
        protected override void OnGotFocus(EventArgs e) { Invalidate(); base.OnGotFocus(e); }
        protected override void OnLostFocus(EventArgs e) { Invalidate(); base.OnLostFocus(e); }
        protected override void OnSelectedIndexChanged(EventArgs e) { Invalidate(); base.OnSelectedIndexChanged(e); }
        protected override void OnDropDownClosed(EventArgs e) { Invalidate(); base.OnDropDownClosed(e); }
        protected override void OnPaintBackground(PaintEventArgs e)
        {
            // las esquinas muestran lo que hay detras
            if (Parent == null) return;
            var st = e.Graphics.Save();
            e.Graphics.TranslateTransform(-Left, -Top);
            var pe = new PaintEventArgs(e.Graphics, new Rectangle(Left, Top, Width, Height));
            InvokePaintBackground(Parent, pe);
            InvokePaint(Parent, pe);
            e.Graphics.Restore(st);
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            OnPaintBackground(e);
            var g = e.Graphics;
            FieldLook.Paint(g, Size, hover.Value, DroppedDown);
            string text = SelectedIndex >= 0 ? GetItemText(Items[SelectedIndex]) : "";
            TextRenderer.DrawText(g, text, Font, new Rectangle(12, 0, Width - 44, Height), Theme.Text,
                                  TextFormatFlags.VerticalCenter | TextFormatFlags.Left | TextFormatFlags.EndEllipsis);
            using (var f = new Font(Glyphs.Font.FontFamily, 8f))
                TextRenderer.DrawText(g, "", f, new Rectangle(Width - 34, 0, 24, Height), Brand.Lerp(Theme.Dim, Color.White, hover.Value),
                                      TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
        }
        protected override void OnDrawItem(DrawItemEventArgs e)
        {
            if (e.Index < 0) return;
            bool sel = (e.State & DrawItemState.Selected) != 0;
            using (var bg = new SolidBrush(Color.FromArgb(28, 26, 42))) e.Graphics.FillRectangle(bg, e.Bounds);
            if (sel)
            {
                Brand.Smooth(e.Graphics);
                var r = new RectangleF(e.Bounds.X + 3, e.Bounds.Y + 2, e.Bounds.Width - 6, e.Bounds.Height - 4);
                using (var p = Brand.Round(r, 6))
                using (var br = new LinearGradientBrush(r, Brand.A(Brand.Pink, 150), Brand.A(Brand.Blue, 150), 0f))
                    e.Graphics.FillPath(br, p);
            }
            TextRenderer.DrawText(e.Graphics, GetItemText(Items[e.Index]), Font, new Rectangle(e.Bounds.X + 10, e.Bounds.Y, e.Bounds.Width - 12, e.Bounds.Height),
                                  sel ? Color.White : Theme.Text, TextFormatFlags.VerticalCenter | TextFormatFlags.Left);
        }
    }

    // Numero con botones - y + (en lugar del NumericUpDown de Windows).
    class Stepper : Clear
    {
        int value, min, max = 100;
        readonly Tween hoverL, hoverR;
        public event EventHandler ValueChanged;
        public Stepper() { hoverL = new Tween(this); hoverR = new Tween(this); Height = 32; Width = 120; Cursor = Cursors.Hand; }
        public int Minimum { get { return min; } set { min = value; } }
        public int Maximum { get { return max; } set { max = value; } }
        public int Value
        {
            get { return value; }
            set
            {
                int v = Math.Max(min, Math.Min(max, value));
                if (v == this.value) return;
                this.value = v;
                Invalidate();
                if (ValueChanged != null) ValueChanged(this, EventArgs.Empty);
            }
        }
        protected override void OnMouseMove(MouseEventArgs e)
        {
            hoverL.To(e.X < Height ? 1 : 0);
            hoverR.To(e.X > Width - Height ? 1 : 0);
            base.OnMouseMove(e);
        }
        protected override void OnMouseLeave(EventArgs e) { hoverL.To(0); hoverR.To(0); base.OnMouseLeave(e); }
        protected override void OnMouseDown(MouseEventArgs e)
        {
            if (e.X < Height) Value--;
            else if (e.X > Width - Height) Value++;
            base.OnMouseDown(e);
        }
        protected override void OnMouseDoubleClick(MouseEventArgs e) { OnMouseDown(e); base.OnMouseDoubleClick(e); }
        protected override void OnMouseWheel(MouseEventArgs e) { Value += e.Delta > 0 ? 1 : -1; base.OnMouseWheel(e); }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            FieldLook.Paint(g, Size, 0, false);
            Brand.Smooth(g);
            for (int side = 0; side < 2; side++)
            {
                float h = side == 0 ? hoverL.Value : hoverR.Value;
                var r = new RectangleF(side == 0 ? 3 : Width - Height + 3, 3, Height - 6, Height - 6);
                if (h > 0.01f)
                    using (var p = Brand.Round(r, 6))
                    using (var br = new SolidBrush(Color.FromArgb((int)(28 * h), 255, 255, 255))) g.FillPath(br, p);
                bool off = side == 0 ? value <= min : value >= max;
                using (var f = new Font(Glyphs.Font.FontFamily, 8f))
                    TextRenderer.DrawText(g, side == 0 ? "" : "", f, Rectangle.Round(r), off ? Color.FromArgb(90, 88, 110) : Brand.Lerp(Theme.Dim, Color.White, h),
                                          TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
            }
            TextRenderer.DrawText(g, value.ToString(), Font, ClientRectangle, Theme.Text, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
        }
    }

    // Desliza un panel desde un costado con una curva suave (transicion entre paginas).
    static class Slide
    {
        public static void In(Control c, int from)
        {
            var timer = new Timer { Interval = 15 };
            int target = 0;
            float step = 0;
            c.Left = from;
            timer.Tick += (s, e) =>
            {
                step += 0.09f;
                float k = 1 - (float)Math.Pow(1 - Math.Min(1f, step), 3);
                c.Left = (int)(from + (target - from) * k);
                if (step >= 1) { c.Left = target; timer.Stop(); timer.Dispose(); }
            };
            timer.Start();
        }
    }
}
