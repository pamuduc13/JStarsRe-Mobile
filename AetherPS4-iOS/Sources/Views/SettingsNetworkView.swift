import SwiftUI

struct SettingsNetworkView: View {
    @AppStorage("networkEnabled") private var networkEnabled: Bool = true

    @State private var onlineId: String = ""
    @State private var password: String = ""
    @State private var hasStoredPassword = false
    @State private var status: String?

    var body: some View {
        Form {
            Section {
                Toggle("Enable Network (ShadNet)", isOn: $networkEnabled)
                Text("Required for online matches. Games sign in to ShadNet (srv.shadps4.net) at boot.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
            }

            Section {
                TextField("Online ID", text: $onlineId)
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled()
                SecureField(hasStoredPassword ? "Password (saved)" : "Password", text: $password)
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled()
                Button("Save Account") { save() }
                    .disabled(onlineId.trimmingCharacters(in: .whitespaces).isEmpty)
                if hasStoredPassword || !onlineId.isEmpty {
                    Button("Remove Account", role: .destructive) { clear() }
                }
                if let status {
                    Text(status)
                        .font(.caption)
                        .foregroundStyle(.secondary)
                }
            } header: {
                Text("ShadNet Account")
            } footer: {
                Text("Use an existing shadPS4 ShadNet account. J-Stars online matches use rooms on ShadNet and connect players peer-to-peer.")
            }
        }
        .navigationTitle("Network")
        .navigationBarTitleDisplayMode(.inline)
        .onAppear(perform: load)
    }

    private func load() {
        var buffer = [CChar](repeating: 0, count: 64)
        var stored: Int32 = 0
        if bachata_get_shadnet_account(&buffer, Int32(buffer.count), &stored) == 0 {
            onlineId = String(cString: buffer)
            hasStoredPassword = stored != 0
        }
    }

    private func save() {
        let id = onlineId.trimmingCharacters(in: .whitespacesAndNewlines)
        let ok = id.withCString { idPtr in
            password.withCString { pwPtr in
                bachata_set_shadnet_account(idPtr, pwPtr) == 0
            }
        }
        password = ""
        load()
        status = ok ? "Saved. Restart the game to sign in." : "Could not save the account."
    }

    private func clear() {
        let ok = bachata_set_shadnet_account("", nil) == 0
        password = ""
        load()
        status = ok ? "Account removed." : "Could not remove the account."
    }
}
