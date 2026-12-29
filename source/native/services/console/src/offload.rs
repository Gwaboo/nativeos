use core::{cell::UnsafeCell, future::poll_fn, pin::pin, task::Poll};

unsafe extern "C" {
    fn lab_async(run: unsafe extern "C" fn(*mut ()), arg: *mut ());
    fn lab_async_done() -> i32;
    fn lab_async_drain();
}

// Only the primary session owns this slot. Its future and the C device
// task alternate on the boot CPU. The executor never polls them in parallel.
struct Drain;
impl Drop for Drain {
    fn drop(&mut self) {
        unsafe { lab_async_drain() };
    }
}
struct Job<F, R> {
    call: Option<F>,
    result: Option<R>,
}
unsafe extern "C" fn run<F: FnOnce() -> R, R>(ptr: *mut ()) {
    let job = ptr.cast::<Job<F, R>>();
    let call = unsafe { (*job).call.take() }.unwrap();
    let result = call();
    unsafe { (*job).result = Some(result) };
}

/// # Safety
/// Only the primary, stack-pinned session may submit. It must await this
/// future directly and complete or drop it before any capture expires.
/// A forgotten or detached future would leave the driver with a stale pointer.
pub(super) async unsafe fn offload<F: FnOnce() -> R, R>(call: F) -> R {
    // The callback may finish immediately or suspend on any number of
    // devices. Keep its address stable until completion, including when
    // the link drops. Drain is destroyed before the pinned job and captures.
    let job = pin!(UnsafeCell::new(Job::<F, R> { call: Some(call), result: None }));
    let ptr = job.get();
    unsafe { lab_async(run::<F, R>, ptr.cast()) };
    let drain = Drain;
    poll_fn(|_| match unsafe { lab_async_done() } {
        0 => Poll::Pending,
        _ => Poll::Ready(()),
    }).await;
    core::mem::forget(drain);
    unsafe { (*ptr).result.take().unwrap() }
}
