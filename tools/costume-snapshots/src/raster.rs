//! A small z-buffered, flat-shaded triangle renderer: an orthographic view turned `yaw` about the
//! vertical, y down as the game's, each face lit from one direction on both its sides.

pub type V3 = [f64; 3];
pub type Tri = [V3; 3];

/// Triangles from `t ax ay az bx by bz cx cy cz` lines; blank lines are skipped.
pub fn parse_tris(text: &str) -> Result<Vec<Tri>, String> {
    let mut out = Vec::new();
    for (n, line) in text.lines().enumerate() {
        let mut words = line.split_whitespace();
        match words.next() {
            None => continue,
            Some("t") => {}
            Some(w) => return Err(format!("line {}: starts with {w:?}, not t", n + 1)),
        }
        let v: Vec<f64> = words.map(str::parse).collect::<Result<_, _>>().map_err(|_| format!("line {}: not a number", n + 1))?;
        if v.len() != 9 {
            return Err(format!("line {}: {} numbers, not 9", n + 1, v.len()));
        }
        out.push([[v[0], v[1], v[2]], [v[3], v[4], v[5]], [v[6], v[7], v[8]]]);
    }
    Ok(out)
}

/// The least and greatest y over every corner.
pub fn y_range<'a>(tris: impl Iterator<Item = &'a Tri>) -> Option<(f64, f64)> {
    let mut range: Option<(f64, f64)> = None;
    for p in tris.flatten() {
        range = Some(match range {
            None => (p[1], p[1]),
            Some((lo, hi)) => (lo.min(p[1]), hi.max(p[1])),
        });
    }
    range
}

fn sub(a: V3, b: V3) -> V3 {
    [a[0] - b[0], a[1] - b[1], a[2] - b[2]]
}
fn cross(a: V3, b: V3) -> V3 {
    [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
}
fn dot(a: V3, b: V3) -> f64 {
    a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
}
fn unit(a: V3) -> V3 {
    let n = dot(a, a).sqrt();
    if n == 0.0 {
        a
    } else {
        [a[0] / n, a[1] / n, a[2] / n]
    }
}

/// Turned `yaw` radians about the vertical; the result's z is depth (less is nearer).
pub fn view(p: V3, yaw: f64) -> V3 {
    let (s, c) = yaw.sin_cos();
    [c * p[0] + s * p[2], p[1], -s * p[0] + c * p[2]]
}

/// How brightly a face is drawn: 0.35 in shadow up to 1.0 facing the light.
pub fn shade(t: &Tri) -> f64 {
    let light = unit([0.4, -0.6, -0.7]);
    let n = unit(cross(sub(t[1], t[0]), sub(t[2], t[0])));
    0.35 + 0.65 * dot(n, light).abs()
}

pub struct Canvas {
    pub width: usize,
    pub height: usize,
    pub rgb: Vec<u8>,
    depth: Vec<f64>,
}

impl Canvas {
    pub fn new(width: usize, height: usize, background: [u8; 3]) -> Canvas {
        let mut rgb = Vec::with_capacity(width * height * 3);
        for _ in 0..width * height {
            rgb.extend_from_slice(&background);
        }
        Canvas { width, height, rgb, depth: vec![f64::INFINITY; width * height] }
    }

    pub fn set(&mut self, x: usize, y: usize, c: [u8; 3]) {
        if x < self.width && y < self.height {
            let i = (y * self.width + x) * 3;
            self.rgb[i..i + 3].copy_from_slice(&c);
        }
    }

    pub fn hline(&mut self, x0: usize, x1: usize, y: usize, c: [u8; 3]) {
        for x in x0..x1 {
            self.set(x, y, c);
        }
    }

    pub fn vline(&mut self, x: usize, y0: usize, y1: usize, c: [u8; 3]) {
        for y in y0..y1 {
            self.set(x, y, c);
        }
    }

    /// A mesh in view at (ox, oy) on the canvas, `scale` pixels to a unit.
    pub fn draw_mesh(&mut self, tris: &[Tri], yaw: f64, ox: f64, oy: f64, scale: f64, colour: [u8; 3]) {
        for t in tris {
            let v = t.map(|p| view(p, yaw));
            let k = shade(&v);
            let c = colour.map(|x| (x as f64 * k).round().clamp(0.0, 255.0) as u8);
            let s = v.map(|p| [ox + p[0] * scale, oy + p[1] * scale, p[2]]);
            self.fill(s, c);
        }
    }

    /// One triangle in canvas pixels (x, y, depth), nearer faces kept.
    fn fill(&mut self, s: [V3; 3], c: [u8; 3]) {
        let area = (s[1][0] - s[0][0]) * (s[2][1] - s[0][1]) - (s[2][0] - s[0][0]) * (s[1][1] - s[0][1]);
        if area.abs() < 1e-9 {
            return;
        }
        let min_x = s.iter().map(|p| p[0]).fold(f64::INFINITY, f64::min).floor().max(0.0) as usize;
        let max_x = s.iter().map(|p| p[0]).fold(f64::NEG_INFINITY, f64::max).ceil().min(self.width as f64 - 1.0);
        let min_y = s.iter().map(|p| p[1]).fold(f64::INFINITY, f64::min).floor().max(0.0) as usize;
        let max_y = s.iter().map(|p| p[1]).fold(f64::NEG_INFINITY, f64::max).ceil().min(self.height as f64 - 1.0);
        if max_x < 0.0 || max_y < 0.0 {
            return;
        }
        for y in min_y..=max_y as usize {
            for x in min_x..=max_x as usize {
                let (px, py) = (x as f64 + 0.5, y as f64 + 0.5);
                let w0 = ((s[1][0] - px) * (s[2][1] - py) - (s[2][0] - px) * (s[1][1] - py)) / area;
                let w1 = ((s[2][0] - px) * (s[0][1] - py) - (s[0][0] - px) * (s[2][1] - py)) / area;
                let w2 = 1.0 - w0 - w1;
                if w0 < 0.0 || w1 < 0.0 || w2 < 0.0 {
                    continue;
                }
                let z = w0 * s[0][2] + w1 * s[1][2] + w2 * s[2][2];
                let i = y * self.width + x;
                if z < self.depth[i] {
                    self.depth[i] = z;
                    self.rgb[i * 3..i * 3 + 3].copy_from_slice(&c);
                }
            }
        }
    }

    /// Averaged down by `factor` in each direction (smooth edges from a larger drawing).
    pub fn downsample(&self, factor: usize) -> Canvas {
        let (w, h) = (self.width / factor, self.height / factor);
        let mut out = Canvas::new(w, h, [0, 0, 0]);
        for y in 0..h {
            for x in 0..w {
                let mut sum = [0u32; 3];
                for dy in 0..factor {
                    for dx in 0..factor {
                        let i = ((y * factor + dy) * self.width + x * factor + dx) * 3;
                        for k in 0..3 {
                            sum[k] += self.rgb[i + k] as u32;
                        }
                    }
                }
                let n = (factor * factor) as u32;
                out.set(x, y, sum.map(|v| ((v + n / 2) / n) as u8));
            }
        }
        out
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_and_refuses() {
        let t = parse_tris("t 0 0 0 1 0 0 0 1 0\n\nt 1 2 3 4 5 6 7 8 9\n").unwrap();
        assert_eq!(t.len(), 2);
        assert_eq!(t[1][2], [7.0, 8.0, 9.0]);
        assert!(parse_tris("q 0 0 0").is_err());
        assert!(parse_tris("t 0 0 0 1").is_err());
        assert!(parse_tris("t 0 0 0 1 0 0 0 x 0").is_err());
    }

    #[test]
    fn range_and_view() {
        let t = parse_tris("t 0 -5 0 1 3 0 0 1 0").unwrap();
        assert_eq!(y_range(t.iter()), Some((-5.0, 3.0)));
        assert_eq!(y_range(std::iter::empty()), None);
        let v = view([1.0, 2.0, 0.0], std::f64::consts::FRAC_PI_2);
        assert!((v[0]).abs() < 1e-12 && v[1] == 2.0 && (v[2] + 1.0).abs() < 1e-12);
    }

    #[test]
    fn nearer_face_wins() {
        let mut c = Canvas::new(20, 20, [0, 0, 0]);
        let far: Tri = [[-1.0, -1.0, 5.0], [1.0, -1.0, 5.0], [0.0, 1.0, 5.0]];
        let near: Tri = [[-1.0, -1.0, 1.0], [1.0, -1.0, 1.0], [0.0, 1.0, 1.0]];
        c.draw_mesh(&[near], 0.0, 10.0, 10.0, 8.0, [0, 200, 0]);
        c.draw_mesh(&[far], 0.0, 10.0, 10.0, 8.0, [200, 0, 0]);
        let i = (10 * 20 + 10) * 3;
        assert_eq!(c.rgb[i], 0);
        assert!(c.rgb[i + 1] > 0);
        assert_eq!(&c.rgb[0..3], &[0, 0, 0]);
    }

    #[test]
    fn downsample_averages() {
        let mut c = Canvas::new(2, 2, [0, 0, 0]);
        c.set(0, 0, [200, 100, 40]);
        let d = c.downsample(2);
        assert_eq!((d.width, d.height), (1, 1));
        assert_eq!(&d.rgb[..], &[50, 25, 10]);
    }
}
