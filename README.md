# ATM Simulator

A beginner-friendly ATM course project with a C++17 REST backend and a plain
HTML, CSS, and JavaScript frontend. The backend keeps accounts, transaction
history, undo records, and the customer queue in memory.

> **Educational demo only:** This is not a real banking system. PINs are stored
> in memory, the API does not enforce an authenticated session, and requests
> are not encrypted. Use only the included demo accounts.

## Features

- Login with a four-digit PIN; an account locks after three incorrect attempts.
- Check balances, deposit, withdraw, and transfer between demo accounts.
- View timestamped transaction history.
- Undo the latest eligible deposit, withdrawal, or transfer.
- Join a FIFO customer queue, see who is next, and serve the next customer.
- CORS-enabled JSON API for the browser frontend.

## Technologies

- C++17
- [cpp-httplib](https://github.com/yhirose/cpp-httplib) 0.72.0 for HTTP
- [nlohmann/json](https://github.com/nlohmann/json) 3.12.0 for JSON
- HTML, CSS, and vanilla JavaScript (`fetch()`); no frontend framework

The required single-header libraries are included in `third_party/`. Their
MIT licenses and notices are included alongside the headers.

## Project structure

```text
ATM-Simulator/
├── .gitignore
├── ATM_Simulator_SRS_Cpp.docx
├── README.md
├── atm_simulator.cpp
├── frontend/
│   ├── index.html
│   ├── script.js
│   └── style.css
├── screenshots/
│   ├── cash deposit.png
│   ├── cashwithdrawal.png
│   ├── login page.png
│   ├── portal.png
│   ├── transaction history.png
│   └── transfer.png
└── third_party/
    ├── httplib.h
    ├── json.hpp
    ├── LICENSE-cpp-httplib.txt
    └── LICENSE-nlohmann-json.txt
```

`.vscode/` contains optional local run tasks and is not required to build or run
the application, so it is excluded. Compiled `.exe` files and the unrelated
archived `old python/` folder are also excluded.

## Data structures

All structures are implemented in `atm_simulator.cpp`.

| Structure | Use | Main operations |
| --- | --- | --- |
| Binary Search Tree | Retained for listing accounts in account-number order. | Insert: O(h); full listing: O(n). |
| Separate-chaining hash table | Indexes accounts by account number. | Average insert/search: O(1); worst case: O(n). |
| Singly linked list | Stores each account's transactions, newest first. | Insert at head: O(1); read history: O(n). |
| Custom linked stack | Stores each account's undo records. | Push/pop/peek: O(1). |
| Custom linked queue | Stores waiting customers in FIFO order. | Enqueue/dequeue/peek: O(1). |

## Requirements and setup

- Windows 10 or later
- MinGW-w64 GCC with C++17 support and `g++` available on `PATH`
- The bundled headers under `third_party/` (no separate library installation
  is needed)

Open PowerShell in the project root and compile:

```powershell
g++ -std=c++17 -O2 -Wall -Wextra -pthread atm_simulator.cpp -o atm_simulator.exe -lws2_32
```

Start the backend in that terminal:

```powershell
.\atm_simulator.exe
```

The API listens at `http://127.0.0.1:5000`. Leave it running, then open
`frontend\index.html` in a browser (for example, double-click it in File
Explorer). CORS is enabled for local frontend requests.

## Demo login credentials

| Account number | Name | PIN | Starting balance |
| --- | --- | --- | ---: |
| `1001` | Ali | `1234` | $5,000.00 |
| `1002` | Sara | `4321` | $8,000.00 |
| `1003` | Ahmed | `1111` | $2,000.00 |
| `1004` | Maya | `2468` | $1,200.00 |

Three consecutive incorrect PIN attempts lock an account until the server is
restarted. Restarting also resets balances, histories, and the queue.

## REST API

Successful responses contain `success`, `message`, and `data`. Error responses
contain `success: false` and a readable `message` and `error`.

| Method | Endpoint | Body or result |
| --- | --- | --- |
| `POST` | `/api/login` | `{"account_number":"1001","pin":"1234"}` |
| `GET` | `/api/accounts/{account_number}/balance` | Current balance |
| `POST` | `/api/accounts/{account_number}/deposit` | `{"amount":500}` |
| `POST` | `/api/accounts/{account_number}/withdraw` | `{"amount":200}` |
| `POST` | `/api/accounts/{account_number}/transfer` | `{"to_account":"1002","amount":200}` |
| `GET` | `/api/accounts/{account_number}/history` | Newest-first transaction records |
| `POST` | `/api/accounts/{account_number}/undo` | Undo latest eligible transaction |
| `POST` | `/api/queue/join` | `{"account_number":"1001"}` |
| `GET` | `/api/queue` | Next customer and queue size |
| `POST` | `/api/queue/next` | Dequeue and serve the next customer |
| `GET` | `/api/accounts` | Optional account listing in BST order |

The frontend submits amounts as JSON numbers. The backend also accepts numeric
strings and rejects malformed, non-finite, or non-positive amounts. A valid
transaction updates the balance and adds history and undo records. Transfer
undo requires the matching record to be on top of both accounts' stacks and
the recipient to still have the transferred funds.

## Screenshots

### Login

![ATM login page with the demo account prefilled and PIN masked](screenshots/login%20page.png)

The login screen shows the demo account number and a masked PIN field.

### Main portal

![ATM account portal showing Ali's account, balance, and transaction panel](screenshots/portal.png)

The portal view shows the signed-in demo customer, balance, account actions,
and recent transaction history.

### Deposit

![Successful cash deposit with updated balance and transaction history](screenshots/cash%20deposit.png)

The deposit example shows a successful deposit notification and the resulting
balance and history entry.

### Withdrawal

![Successful cash withdrawal with the updated balance and history](screenshots/cashwithdrawal.png)

The withdrawal example shows the success notification, reduced balance, and
withdrawal transaction in the history.

### Transfer

![Successful transfer to account 1002 with updated balance and history](screenshots/transfer.png)

The transfer example shows the confirmation for a transfer to account 1002 and
the corresponding sender-side history entry.

### Transaction history and queue

![Transaction history table and customer queue panel](screenshots/transaction%20history.png)

This view shows timestamped deposit, withdrawal, and transfer entries together
with the waiting-queue status.
