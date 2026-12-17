PowerPolicy policy{4, false, 0, 60};
JournalHealth journalState = JournalHealth::Saved;
RadioHealth radioHealth() const override
{
    return {869.525f, 7, 0.6f, false, 3980};
}
JournalHealth journalHealth() const override
{
    return journalState;
}
bool cardReady() const override
{
    return true;
}
bool retryJournal() override
{
    if (!saveOk)
        return false;
    journalState = JournalHealth::Writing;
    return true;
}
PowerPolicy powerPolicy() const override
{
    return policy;
}
bool savePowerPolicy(const PowerPolicy &p) override
{
    if (!saveOk || settingsLocked)
        return false;
    policy = p;
    return true;
}
