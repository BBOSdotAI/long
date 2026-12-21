// C side of spike A.

int spike_add(int a, int b) { return a + b; }

int spike_call_back(int (*callback)(int), int value) { return callback(value) + 1; }
