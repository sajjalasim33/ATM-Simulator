const API_BASE = "http://127.0.0.1:5000/api";

const loginPanel = document.querySelector("#login-panel");
const atmPanel = document.querySelector("#atm-panel");
const notice = document.querySelector("#notice");
let currentAccount = null;

async function apiRequest(path, options = {}) {
  const response = await fetch(`${API_BASE}${path}`, {
    ...options,
    headers: {
      "Content-Type": "application/json",
      ...(options.headers || {}),
    },
  });
  const result = await response.json();
  if (!response.ok || !result.success) {
    throw new Error(result.message || "The request could not be completed.");
  }
  return result.data;
}

function showNotice(message, isError = false) {
  notice.textContent = message;
  notice.classList.toggle("error", isError);
  notice.hidden = false;
}

function formatMoney(amount) {
  return new Intl.NumberFormat("en-US", {
    style: "currency",
    currency: "USD",
  }).format(amount);
}

function accountPath(action) {
  return `/accounts/${encodeURIComponent(currentAccount.account_number)}/${action}`;
}

function amountValue(selector) {
  const amount = document.querySelector(selector).valueAsNumber;
  if (!Number.isFinite(amount) || amount <= 0) {
    throw new Error("Enter an amount greater than zero.");
  }
  return amount;
}

async function refreshBalance() {
  const data = await apiRequest(accountPath("balance"));
  document.querySelector("#balance-value").textContent = formatMoney(data.balance);
}

function formatDate(timestamp) {
  return new Date(timestamp).toLocaleString([], {
    dateStyle: "short",
    timeStyle: "short",
  });
}

async function refreshHistory() {
  const transactions = await apiRequest(accountPath("history"));
  const table = document.querySelector("#history-table");
  const empty = document.querySelector("#empty-history");
  const rows = document.querySelector("#history-rows");
  rows.replaceChildren();

  // The C++ backend returns the linked-list history newest first.
  for (const transaction of transactions) {
    const row = document.createElement("tr");
    const title = document.createElement("td");
    const date = document.createElement("td");
    const amount = document.createElement("td");
    title.textContent = transaction.description;
    date.textContent = formatDate(transaction.timestamp);
    amount.textContent = formatMoney(transaction.amount);
    amount.className = "amount-cell";
    row.append(title, date, amount);
    rows.append(row);
  }

  const hasTransactions = transactions.length > 0;
  table.hidden = !hasTransactions;
  empty.hidden = hasTransactions;
}

async function refreshQueue() {
  const status = await apiRequest("/queue");
  const next = status.next_customer;
  document.querySelector("#next-customer").textContent = next
    ? `${next.name} (${next.account_number})`
    : "Nobody waiting";
  document.querySelector("#queue-count").textContent =
    `${status.waiting_count} waiting`;
}

async function refreshAccountPanels() {
  await Promise.all([refreshBalance(), refreshHistory(), refreshQueue()]);
}

async function submitTransaction(form, action, payload) {
  form.addEventListener("submit", async (event) => {
    event.preventDefault();
    try {
      const data = await apiRequest(accountPath(action), {
        method: "POST",
        body: JSON.stringify(payload()),
      });
      form.reset();
      await Promise.all([refreshBalance(), refreshHistory()]);
      showNotice(data.transaction.description || "Transaction completed.");
    } catch (error) {
      showNotice(error.message, true);
    }
  });
}

document.querySelector("#login-form").addEventListener("submit", async (event) => {
  event.preventDefault();
  const form = event.currentTarget;
  const accountNumber = form.elements.account_number.value.trim();
  const pin = form.elements.pin.value;

  try {
    currentAccount = await apiRequest("/login", {
      method: "POST",
      body: JSON.stringify({ account_number: accountNumber, pin }),
    });
    document.querySelector("#customer-name").textContent = currentAccount.name;
    document.querySelector("#customer-number").textContent =
      currentAccount.account_number;
    loginPanel.hidden = true;
    atmPanel.hidden = false;
    notice.hidden = true;
    await refreshAccountPanels();
  } catch (error) {
    showNotice(error.message, true);
  }
});

submitTransaction(
  document.querySelector("#deposit-form"),
  "deposit",
  () => ({ amount: amountValue("#deposit-amount") }),
);
submitTransaction(
  document.querySelector("#withdraw-form"),
  "withdraw",
  () => ({ amount: amountValue("#withdraw-amount") }),
);
submitTransaction(
  document.querySelector("#transfer-form"),
  "transfer",
  () => ({
    to_account: document.querySelector("#destination-account").value.trim(),
    amount: amountValue("#transfer-amount"),
  }),
);

document.querySelector("#undo-button").addEventListener("click", async () => {
  try {
    await apiRequest(accountPath("undo"), { method: "POST" });
    await Promise.all([refreshBalance(), refreshHistory()]);
    showNotice("The most recent transaction was undone.");
  } catch (error) {
    showNotice(error.message, true);
  }
});

document.querySelector("#refresh-balance").addEventListener("click", async () => {
  try {
    await refreshBalance();
    showNotice("Balance updated.");
  } catch (error) {
    showNotice(error.message, true);
  }
});

document.querySelector("#refresh-history").addEventListener("click", async () => {
  try {
    await refreshHistory();
    showNotice("Transaction history updated.");
  } catch (error) {
    showNotice(error.message, true);
  }
});

document.querySelector("#join-queue").addEventListener("click", async () => {
  try {
    const data = await apiRequest("/queue/join", {
      method: "POST",
      body: JSON.stringify({
        account_number: currentAccount.account_number,
      }),
    });
    await refreshQueue();
    showNotice(
      `${data.joined.name} joined the queue. There are ${data.waiting_count} waiting.`,
    );
  } catch (error) {
    showNotice(error.message, true);
  }
});

document.querySelector("#serve-next").addEventListener("click", async () => {
  try {
    const data = await apiRequest("/queue/next", { method: "POST" });
    await refreshQueue();
    showNotice(`${data.served_customer.name} was served.`);
  } catch (error) {
    showNotice(error.message, true);
  }
});

document.querySelector("#logout-button").addEventListener("click", () => {
  currentAccount = null;
  atmPanel.hidden = true;
  loginPanel.hidden = false;
  document.querySelector("#login-form").reset();
  notice.hidden = true;
});
