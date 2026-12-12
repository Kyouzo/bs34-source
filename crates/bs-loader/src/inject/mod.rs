//! Injection strategies share the NT resolver and the assembly stub.

pub mod hide;
pub mod load_library;
pub mod manual_map;
pub mod nt;
pub mod shellcode;

pub use nt::enable_debug_privilege;
