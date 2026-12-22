//! Vectors, turns and colors, laid out as the engine has them
use std::ops::{Add, AddAssign, Div, DivAssign, Mul, MulAssign, Neg, Sub, SubAssign};

macro_rules! vector {
    ($name:ident, $make:ident, $($p:ident),+) => {
        #[repr(C)]
        #[derive(Clone, Copy, Debug, Default, PartialEq)]
        pub struct $name { $(pub $p: f32),+ }
        pub const fn $make($($p: f32),+) -> $name { $name { $($p),+ } }
        impl $name {
            pub const ZERO: $name = $name { $($p: 0.0),+ };
            pub const ONE: $name = $name { $($p: 1.0),+ };
            pub const fn new($($p: f32),+) -> $name { $name { $($p),+ } }
            pub fn dot(self, o: $name) -> f32 { 0.0 $(+ self.$p * o.$p)+ }
            pub fn length(self) -> f32 { self.dot(self).sqrt() }
            pub fn distance(self, o: $name) -> f32 { (self - o).length() }
            /// The same direction with a length of 1; one without a length stays as it is
            pub fn normalized(self) -> $name { let l = self.length(); if l > 0.0 { self / l } else { self } }
            pub fn lerp(self, o: $name, t: f32) -> $name { self + (o - self) * t }
        }
        impl Add for $name { type Output = $name; fn add(self, o: $name) -> $name { $name { $($p: self.$p + o.$p),+ } } }
        impl Sub for $name { type Output = $name; fn sub(self, o: $name) -> $name { $name { $($p: self.$p - o.$p),+ } } }
        impl Mul for $name { type Output = $name; fn mul(self, o: $name) -> $name { $name { $($p: self.$p * o.$p),+ } } }
        impl Mul<f32> for $name { type Output = $name; fn mul(self, s: f32) -> $name { $name { $($p: self.$p * s),+ } } }
        impl Mul<$name> for f32 { type Output = $name; fn mul(self, v: $name) -> $name { v * self } }
        impl Div<f32> for $name { type Output = $name; fn div(self, s: f32) -> $name { $name { $($p: self.$p / s),+ } } }
        impl Neg for $name { type Output = $name; fn neg(self) -> $name { $name { $($p: -self.$p),+ } } }
        impl AddAssign for $name { fn add_assign(&mut self, o: $name) { *self = *self + o; } }
        impl SubAssign for $name { fn sub_assign(&mut self, o: $name) { *self = *self - o; } }
        impl MulAssign<f32> for $name { fn mul_assign(&mut self, s: f32) { *self = *self * s; } }
        impl DivAssign<f32> for $name { fn div_assign(&mut self, s: f32) { *self = *self / s; } }
    };
}
vector!(Vector2, vector2, x, y);
vector!(Vector3, vector3, x, y, z);
vector!(Vector4, vector4, x, y, z, w);

impl Vector3 {
    pub const UP: Vector3 = Vector3 { x: 0.0, y: 1.0, z: 0.0 };
    pub fn cross(self, o: Vector3) -> Vector3 {
        Vector3 { x: self.y * o.z - self.z * o.y, y: self.z * o.x - self.x * o.z, z: self.x * o.y - self.y * o.x }
    }
}

/// A turn
#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Quaternion { pub x: f32, pub y: f32, pub z: f32, pub w: f32 }
pub const fn quaternion(x: f32, y: f32, z: f32, w: f32) -> Quaternion { Quaternion { x, y, z, w } }
impl Default for Quaternion { fn default() -> Self { Quaternion::IDENTITY } }
impl Quaternion {
    pub const IDENTITY: Quaternion = Quaternion { x: 0.0, y: 0.0, z: 0.0, w: 1.0 };
    /// A turn by an angle in radians
    pub fn around(axis: Vector3, angle: f32) -> Quaternion {
        let a = axis.normalized() * (angle / 2.0).sin();
        Quaternion { x: a.x, y: a.y, z: a.z, w: (angle / 2.0).cos() }
    }
}
/// First `o`, then `self`
impl Mul for Quaternion {
    type Output = Quaternion;
    fn mul(self, o: Quaternion) -> Quaternion {
        Quaternion {
            x: self.w * o.x + self.x * o.w + self.y * o.z - self.z * o.y,
            y: self.w * o.y - self.x * o.z + self.y * o.w + self.z * o.x,
            z: self.w * o.z + self.x * o.y - self.y * o.x + self.z * o.w,
            w: self.w * o.w - self.x * o.x - self.y * o.y - self.z * o.z,
        }
    }
}
/// The vector, turned
impl Mul<Vector3> for Quaternion {
    type Output = Vector3;
    fn mul(self, v: Vector3) -> Vector3 {
        let q = Vector3 { x: self.x, y: self.y, z: self.z };
        let t = q.cross(v) * 2.0;
        v + t * self.w + q.cross(t)
    }
}

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Color { pub r: u8, pub g: u8, pub b: u8, pub a: u8 }
pub const fn color(r: u8, g: u8, b: u8, a: u8) -> Color { Color { r, g, b, a } }
impl Default for Color { fn default() -> Self { Color { r: 0, g: 0, b: 0, a: 255 } } }

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Ray { pub position: Vector3, pub direction: Vector3 }
