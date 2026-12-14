// 다시 접속하기 전에 기다리는 시간. C++ ReconnectTimer에 해당
// 1, 2, 4초…로 늘려 가다가 최대값에서 멈추고, 접속에 성공하면 다시 1초부터

export class ReconnectTimer {
    private attempt = 0;
    private timer: ReturnType<typeof setTimeout> | null = null;

    constructor(private readonly maxDelayMs: number) {}

    // 최대값이 0이면 다시 접속하지 않음
    get enabled(): boolean {
        return this.maxDelayMs > 0;
    }

    // 다음 시도를 예약하고, 시간이 되면 onDue를 부름
    startNext(onDue: () => void): void {
        this.cancel();
        ++this.attempt;
        const delay = Math.min(1000 * 2 ** Math.min(this.attempt - 1, 30), this.maxDelayMs);
        console.info(`[realtime-net] reconnecting in ${delay / 1000}s (attempt ${this.attempt})`);
        this.timer = setTimeout(() => {
            this.timer = null;
            onDue();
        }, delay);
    }

    reset(): void {
        this.attempt = 0;
    }

    cancel(): void {
        if (this.timer !== null) {
            clearTimeout(this.timer);
            this.timer = null;
        }
    }
}
