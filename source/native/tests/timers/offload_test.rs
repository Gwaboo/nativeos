// Run the console helper against a single cooperative C callback slot.
// Each host test thread represents an independent boot CPU.
#[path = "../../services/console/src/offload.rs"]
mod offload;

// Tests drive each future to completion or explicitly drop it while
// its borrowed buffers and the single-threaded callback slot are live.
fn offload<F: FnOnce() -> R, R>(call: F) -> impl std::future::Future<Output = R> {
    unsafe { offload::offload(call) }
}
use std::{
    cell::RefCell,
    future::Future,
    pin::Pin,
    task::{Context, Poll, Waker},
};

type Callback = unsafe extern "C" fn(*mut ());
#[derive(Default)]
struct Slot {
    job: Option<(Callback, *mut ())>,
    ready: bool,
    immediate: bool,
    log: Vec<&'static str>,
}
thread_local!(static SLOT: RefCell<Slot> = RefCell::new(Slot::default()));

fn record(event: &'static str) {
    SLOT.with_borrow_mut(|s| s.log.push(event));
}
fn complete() {
    let (run, arg) = SLOT.with_borrow_mut(|s| s.job.take().unwrap());
    // Release the fixture borrow before entering the callback.
    unsafe { run(arg) };
    SLOT.with_borrow_mut(|s| s.ready = true);
}
#[no_mangle]
extern "C" fn lab_async(run: Callback, arg: *mut ()) {
    let immediate = SLOT.with_borrow_mut(|s| {
        assert!(!s.ready && s.job.is_none());
        s.job = Some((run, arg));
        s.immediate
    });
    if immediate {
        complete();
    }
}
#[no_mangle]
extern "C" fn lab_async_done() -> i32 {
    SLOT.with_borrow_mut(|s| std::mem::take(&mut s.ready) as i32)
}
#[no_mangle]
extern "C" fn lab_async_drain() {
    record("drain");
    if SLOT.with_borrow(|s| s.job.is_some()) {
        complete();
    }
    assert_eq!(lab_async_done(), 1);
    record("drained");
}

fn poll<F: Future>(f: Pin<&mut F>) -> Poll<F::Output> {
    f.poll(&mut Context::from_waker(Waker::noop()))
}
fn reuse() {
    SLOT.with_borrow_mut(|s| {
        assert!(s.job.is_none() && !s.ready);
        s.immediate = true;
    });
    for value in [7, 12] {
        let mut f = Box::pin(offload(|| value));
        assert_eq!(poll(f.as_mut()), Poll::Ready(value));
    }
    SLOT.with_borrow(|s| assert!(s.job.is_none() && !s.ready));
}

#[test]
fn unpolled_drop_and_immediate_completion_skip_drain() {
    drop(offload(|| record("unexpected call")));
    reuse();
    SLOT.with_borrow(|s| assert!(s.log.is_empty()));
}

#[test]
fn deferred_callback_mutates_borrowed_buffer_once() {
    let mut bytes = [0u8; 4];
    {
        let mut f = Box::pin(offload(|| {
            record("write");
            bytes[1..3].copy_from_slice(&[12, 34]);
            bytes[2]
        }));
        for _ in 0..5 {
            assert_eq!(poll(f.as_mut()), Poll::Pending);
        }
        SLOT.with_borrow(|s| assert!(s.log.is_empty()));
        complete();
        assert_eq!(poll(f.as_mut()), Poll::Ready(34));
    }
    assert_eq!(bytes, [0, 12, 34, 0]);
    reuse();
    SLOT.with_borrow(|s| assert_eq!(s.log, ["write"]));
}

struct Buffer([u8; 8]);
impl Drop for Buffer {
    fn drop(&mut self) {
        assert_eq!(self.0[7], 42);
        record("buffer freed");
    }
}
struct Output;
impl Drop for Output {
    fn drop(&mut self) {
        record("result freed");
    }
}
fn cancel(already_done: bool) {
    // The session owns the buffer. The callback only borrows it, and its
    // unconsumed return value belongs to the nested future until drop.
    let mut session = Box::pin(async {
        let mut buffer = Buffer([0; 8]);
        let _result = offload(|| {
            record("write");
            buffer.0[7] = 42;
            Output
        })
        .await;
    });
    assert!(poll(session.as_mut()).is_pending());
    if already_done {
        complete();
    }
    drop(session);
    reuse();
}

#[test]
fn disconnect_before_callback_drains_live_borrow() {
    cancel(false);
    SLOT.with_borrow(|s| {
        assert_eq!(
            s.log,
            ["drain", "write", "drained", "result freed", "buffer freed"]
        );
    });
}

#[test]
fn disconnect_after_callback_releases_unpolled_result() {
    cancel(true);
    SLOT.with_borrow(|s| {
        assert_eq!(
            s.log,
            ["write", "drain", "drained", "result freed", "buffer freed"]
        );
    });
}
