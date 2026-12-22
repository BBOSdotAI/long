# @long-apps/api

The frontend API of a [Long](https://github.com/BBOSdotAI/long) desktop app: call Rattle commands and listen to their events.

```ts
import { invoke, listen } from '@long-apps/api';

const greeting = await invoke<string>('greet', { name: 'Ada' }); // rejects with a LongError
const stop = listen<{ n: number }>('tick', (payload) => console.log(payload.n));
```

It works only inside a Long app window. The command must be registered and allowed in the app's `src-rattle/src/main.rt`.

Licensed under Apache-2.0 OR MIT.
