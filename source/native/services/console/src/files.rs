// Only the transport owns the channel. The C file engine gets one bounded
// turn at a time and releases its borrowed buffers before each yield.
use super::*;
unsafe extern "C" {
    fn ws_remote_end();
    fn ws_remote_active() -> i32;
    fn sftp_step(frame:*mut u8,n:u32,cursor:*mut u32,first:i32)->i32;
}
pub(super) async fn release() {
    if unsafe { ws_remote_active() } != 0 {
        unsafe { offload(|| ws_remote_end()) }.await;
    }
}
pub struct Frame([u8;128*1024]);
impl Frame {
    pub const fn new()->Self { Self([0;128*1024]) }
}
pub async fn run<T:Behavior>(
    mut ch:zssh::Channel<'_, '_, T>,runnable:&core::cell::Cell<bool>,o:&mut Frame,
)->Result<(),TransportError<T>> {
    let mut first=true;
    let mut budget=0;
    let status='session:loop {
        let mut header=[0;4];
        let got=ch.read_exact_stdin(&mut header).await?;
        if got==0 { break 0; }
        let n=u32::from_be_bytes(header) as usize;
        let b=&mut o.0;
        if got!=4 || n<5 || n>b.len() || ch.read_exact_stdin(&mut b[..n]).await?!=n { break 1; }
        if budget!=0 && (b[0]==5 || budget+n>32768) {
            yield_turn(runnable).await;
            budget=0;
        }
        let mut cursor=0;
        let len=loop {
            let result=unsafe { offload(|| sftp_step(b.as_mut_ptr(),n as u32,&mut cursor,first as i32)).await };
            if result<0 { break 'session 1; }
            if result>0 { break result as usize; }
            yield_turn(runnable).await;
            budget=0;
        };
        first=false;
        ch.write_all_stdout(&b[..len]).await?;
        budget+=(n+len).max(4096);
        if budget>=32768 {
            yield_turn(runnable).await;
            budget=0;
        }
    };
    release().await;
    ch.exit(status).await
}
