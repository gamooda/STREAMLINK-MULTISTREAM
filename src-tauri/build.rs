use std::fs;
use std::path::Path;

fn main() {
    println!("cargo:rerun-if-changed=build.rs");
    if std::env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("windows") {
        generate_icon(Path::new("icons/icon.ico")).expect("Application icon generation failed");
    }
    tauri_build::build();
    if std::env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("windows") {
        let mut resource = winresource::WindowsResource::new();
        resource
            .set_icon("icons/icon.ico")
            .set("FileDescription", "Streamlink Multistream")
            .set("ProductName", "Streamlink Multistream")
            .set("OriginalFilename", "StreamlinkMultistream.exe");
        resource.compile().expect("Windows application resources could not be compiled");
    }
}

fn generate_icon(path: &Path) -> std::io::Result<()> {
    let sizes = [256u32, 128, 64, 48, 32, 16];
    let images = sizes.iter().map(|size| (*size, dib_image(*size))).collect::<Vec<_>>();
    let header_size = 6usize;
    let entry_size = 16usize;
    let mut offset = header_size + entry_size * images.len();
    let mut output = Vec::new();
    push_u16(&mut output, 0);
    push_u16(&mut output, 1);
    push_u16(&mut output, images.len() as u16);

    for (size, data) in &images {
        output.push(if *size == 256 { 0 } else { *size as u8 });
        output.push(if *size == 256 { 0 } else { *size as u8 });
        output.push(0);
        output.push(0);
        push_u16(&mut output, 1);
        push_u16(&mut output, 32);
        push_u32(&mut output, data.len() as u32);
        push_u32(&mut output, offset as u32);
        offset += data.len();
    }

    for (_, data) in images {
        output.extend_from_slice(&data);
    }

    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent)?;
    }
    fs::write(path, output)
}

fn dib_image(size: u32) -> Vec<u8> {
    let width = size as i32;
    let height = (size * 2) as i32;
    let pixel_bytes = (size * size * 4) as u32;
    let mask_stride = ((size + 31) / 32) * 4;
    let mask_bytes = mask_stride * size;
    let mut output = Vec::with_capacity(40 + pixel_bytes as usize + mask_bytes as usize);
    push_u32(&mut output, 40);
    push_i32(&mut output, width);
    push_i32(&mut output, height);
    push_u16(&mut output, 1);
    push_u16(&mut output, 32);
    push_u32(&mut output, 0);
    push_u32(&mut output, pixel_bytes + mask_bytes);
    push_i32(&mut output, 0);
    push_i32(&mut output, 0);
    push_u32(&mut output, 0);
    push_u32(&mut output, 0);

    for y in (0..size).rev() {
        for x in 0..size {
            let color = antialiased_pixel(x, y, size);
            output.extend_from_slice(&[color[2], color[1], color[0], color[3]]);
        }
    }

    output.resize(output.len() + mask_bytes as usize, 0);
    output
}

fn antialiased_pixel(x: u32, y: u32, size: u32) -> [u8; 4] {
    let mut sum = [0u32; 4];
    let samples = 4u32;
    for sy in 0..samples {
        for sx in 0..samples {
            let px = (x as f32 + (sx as f32 + 0.5) / samples as f32) / size as f32;
            let py = (y as f32 + (sy as f32 + 0.5) / samples as f32) / size as f32;
            let color = icon_pixel(px, py);
            for channel in 0..4 {
                sum[channel] += color[channel] as u32;
            }
        }
    }
    let count = samples * samples;
    [
        (sum[0] / count) as u8,
        (sum[1] / count) as u8,
        (sum[2] / count) as u8,
        (sum[3] / count) as u8,
    ]
}

fn icon_pixel(x: f32, y: f32) -> [u8; 4] {
    let background = rounded_rect_distance(x, y, 0.045, 0.045, 0.955, 0.955, 0.215);
    if background > 0.0 {
        return [0, 0, 0, 0];
    }

    let t = ((y - 0.045) / 0.91).clamp(0.0, 1.0);
    let mut color = blend([39, 20, 61, 255], [14, 14, 18, 255], t);

    color = panel(color, x, y, 0.145, 0.255, 0.565, 0.715, 0.068, 0.024, [34, 24, 48, 255], [111, 62, 171, 255]);
    color = panel(color, x, y, 0.455, 0.155, 0.865, 0.625, 0.068, 0.024, [27, 22, 39, 255], [161, 92, 255, 255]);
    color = panel(color, x, y, 0.205, 0.355, 0.795, 0.805, 0.074, 0.024, [22, 19, 29, 255], [190, 139, 255, 255]);

    if rounded_rect_distance(x, y, 0.272, 0.414, 0.365, 0.442, 0.014) <= 0.0 {
        color = [145, 71, 255, 255];
    }
    if (x - 0.727).powi(2) + (y - 0.428).powi(2) <= 0.016f32.powi(2) {
        color = [77, 255, 151, 255];
    }

    if triangle_contains(x, y, (0.425, 0.505), (0.425, 0.675), (0.605, 0.590)) {
        color = [190, 139, 255, 255];
    }
    if triangle_contains(x, y, (0.458, 0.532), (0.458, 0.648), (0.577, 0.590)) {
        color = [255, 255, 255, 255];
    }

    if rounded_rect_distance(x, y, 0.465, 0.805, 0.535, 0.855, 0.016) <= 0.0 {
        color = [190, 139, 255, 255];
    }
    if rounded_rect_distance(x, y, 0.385, 0.855, 0.615, 0.885, 0.014) <= 0.0 {
        color = [145, 71, 255, 255];
    }

    color
}

fn panel(
    base: [u8; 4],
    x: f32,
    y: f32,
    left: f32,
    top: f32,
    right: f32,
    bottom: f32,
    radius: f32,
    stroke: f32,
    fill: [u8; 4],
    border: [u8; 4],
) -> [u8; 4] {
    let distance = rounded_rect_distance(x, y, left, top, right, bottom, radius);
    if distance > 0.0 {
        base
    } else if distance > -stroke {
        border
    } else {
        fill
    }
}

fn rounded_rect_distance(x: f32, y: f32, left: f32, top: f32, right: f32, bottom: f32, radius: f32) -> f32 {
    let center_x = (left + right) * 0.5;
    let center_y = (top + bottom) * 0.5;
    let half_x = (right - left) * 0.5 - radius;
    let half_y = (bottom - top) * 0.5 - radius;
    let qx = (x - center_x).abs() - half_x;
    let qy = (y - center_y).abs() - half_y;
    qx.max(0.0).hypot(qy.max(0.0)) + qx.max(qy).min(0.0) - radius
}

fn triangle_contains(x: f32, y: f32, a: (f32, f32), b: (f32, f32), c: (f32, f32)) -> bool {
    let d1 = sign((x, y), a, b);
    let d2 = sign((x, y), b, c);
    let d3 = sign((x, y), c, a);
    let negative = d1 < 0.0 || d2 < 0.0 || d3 < 0.0;
    let positive = d1 > 0.0 || d2 > 0.0 || d3 > 0.0;
    !(negative && positive)
}

fn sign(point: (f32, f32), a: (f32, f32), b: (f32, f32)) -> f32 {
    (point.0 - b.0) * (a.1 - b.1) - (a.0 - b.0) * (point.1 - b.1)
}

fn blend(a: [u8; 4], b: [u8; 4], t: f32) -> [u8; 4] {
    let mut result = [0u8; 4];
    for index in 0..4 {
        result[index] = (a[index] as f32 * (1.0 - t) + b[index] as f32 * t).round() as u8;
    }
    result
}

fn push_u16(output: &mut Vec<u8>, value: u16) {
    output.extend_from_slice(&value.to_le_bytes());
}

fn push_u32(output: &mut Vec<u8>, value: u32) {
    output.extend_from_slice(&value.to_le_bytes());
}

fn push_i32(output: &mut Vec<u8>, value: i32) {
    output.extend_from_slice(&value.to_le_bytes());
}
