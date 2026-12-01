use std::io::Cursor;
use std::os::raw::c_int;
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::ptr;
use std::slice;

use lepton_jpeg::{EnabledFeatures, DEFAULT_THREAD_POOL};

#[unsafe(no_mangle)]
pub unsafe extern "C" fn decode_lepton(
    lep_file_buf: *const u8,
    lep_file_size: usize,
    jpeg_data: *mut *mut u8,
    jpeg_size: *mut c_int,
) -> bool {
    if jpeg_data.is_null() || jpeg_size.is_null() {
        return false;
    }

    unsafe {
        *jpeg_data = ptr::null_mut();
        *jpeg_size = 0;
    }

    if lep_file_buf.is_null() || lep_file_size == 0 {
        return false;
    }

    catch_unwind(AssertUnwindSafe(|| unsafe {
        decode_lepton_inner(lep_file_buf, lep_file_size, jpeg_data, jpeg_size)
    }))
    .unwrap_or(false)
}

unsafe fn decode_lepton_inner(
    lep_file_buf: *const u8,
    lep_file_size: usize,
    jpeg_data: *mut *mut u8,
    jpeg_size: *mut c_int,
) -> bool {
    let lep = unsafe { slice::from_raw_parts(lep_file_buf, lep_file_size) };
    let mut reader = Cursor::new(lep);
    let mut output = Vec::new();

    if lepton_jpeg::decode_lepton(
        &mut reader,
        &mut output,
        &EnabledFeatures::compat_lepton_vector_read(),
        &DEFAULT_THREAD_POOL,
    )
    .is_err()
    {
        return false;
    }

    let Ok(size) = c_int::try_from(output.len()) else {
        return false;
    };

    let mut output = output.into_boxed_slice();
    let ptr = output.as_mut_ptr();
    std::mem::forget(output);

    unsafe {
        *jpeg_data = ptr;
        *jpeg_size = size;
    }

    true
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn free_lepton_buffer(jpeg_data: *mut u8, jpeg_size: c_int) {
    if jpeg_data.is_null() || jpeg_size <= 0 {
        return;
    }

    unsafe {
        drop(Box::from_raw(slice::from_raw_parts_mut(
            jpeg_data,
            jpeg_size as usize,
        )));
    }
}
